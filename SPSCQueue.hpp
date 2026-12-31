#ifndef SPSCQUEUE_HPP
#define SPSCQUEUE_HPP

#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <linux/mman.h>
#include <new>
#include <stdexcept>
#include <sys/mman.h>
#include <sys/stat.h>
#include <type_traits>
#include <utility>
#include <unistd.h>

#ifndef force_inline
#define force_inline __attribute__ ((__always_inline__))
#endif

namespace PerfUtil
{

template <class T>
class SPSCQueue;

template <class T>
class SHMSPSCQueue;

namespace SPSCQueueDetail
{

template <class T>
struct RuntimeStorage
{
    static_assert(std::is_trivially_copyable<T>::value, "T must be trivially copyable");
    static_assert(std::atomic<uint32_t>::is_always_lock_free, "std::atomic<uint32_t> must be lock-free for shared memory");

    struct alignas(128) Header
    {
        std::atomic<uint32_t> Head;
        uint32_t CachedTail;
        alignas(128) std::atomic<uint32_t> Tail;
        uint32_t CachedHead;
    };

    static constexpr size_t CacheLineBytes = 128;
    static constexpr size_t DataOffset = (sizeof(Header) + alignof(T) - 1) / alignof(T) * alignof(T);
    static constexpr size_t StorageAlignment = alignof(Header) > alignof(T) ? alignof(Header) : alignof(T);

    static_assert(sizeof(Header) >= 2 * CacheLineBytes, "queue cursors must occupy separate cache lines");
    static_assert(offsetof(Header, Tail) >= CacheLineBytes, "producer and consumer cursors must not share a cache line");
    static_assert(offsetof(Header, CachedHead) >= CacheLineBytes, "producer and consumer caches must not share a cache line");
    static_assert(alignof(T) <= StorageAlignment, "invalid queue storage alignment");

    static constexpr bool IsValidCapacity(size_t capacity) noexcept
    {
        return capacity != 0 &&
               capacity <= static_cast<size_t>(std::numeric_limits<uint32_t>::max()) &&
               !(capacity & (capacity - 1));
    }

    static bool CalculateLayout(size_t capacity, size_t& requiredBytes) noexcept
    {
        if(!IsValidCapacity(capacity))
        {
            return false;
        }

        const size_t elementBytes = sizeof(T);
        if(capacity > (std::numeric_limits<size_t>::max() - DataOffset) / elementBytes)
        {
            return false;
        }

        requiredBytes = DataOffset + capacity * elementBytes;
        return true;
    }

    static Header* Initialize(void* memory) noexcept
    {
        Header* header = ::new (memory) Header();
        header->Head.store(0, std::memory_order_relaxed);
        header->CachedTail = 0;
        header->Tail.store(0, std::memory_order_relaxed);
        header->CachedHead = 0;
        return header;
    }

    static T* GetData(Header* header) noexcept
    {
        return reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(header) + DataOffset);
    }

    static const T* GetData(const Header* header) noexcept
    {
        return reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(header) + DataOffset);
    }
};

}

template <class T>
class SPSCQueue
{
public:
    using Storage = SPSCQueueDetail::RuntimeStorage<T>;
    using Header = typename Storage::Header;

    explicit SPSCQueue(size_t capacity)
    {
        size_t requiredBytes = 0;
        if(!Storage::CalculateLayout(capacity, requiredBytes))
        {
            throw std::invalid_argument("invalid SPSC queue capacity");
        }

        void* memory = ::operator new(requiredBytes, std::align_val_t(Storage::StorageAlignment));
        m_Header = Storage::Initialize(memory);
        m_Capacity = capacity;
        m_CapacityMask = static_cast<uint32_t>(capacity - 1);
        m_OwnsStorage = true;
    }

    SPSCQueue(const SPSCQueue&) = delete;
    SPSCQueue& operator=(const SPSCQueue&) = delete;

    SPSCQueue(SPSCQueue&& other) noexcept
        : m_Header(other.m_Header),
          m_Capacity(other.m_Capacity),
          m_CapacityMask(other.m_CapacityMask),
          m_OwnsStorage(other.m_OwnsStorage)
    {
        other.Clear();
    }

    SPSCQueue& operator=(SPSCQueue&& other) noexcept
    {
        if(this != &other)
        {
            ReleaseOwnedStorage();
            m_Header = other.m_Header;
            m_Capacity = other.m_Capacity;
            m_CapacityMask = other.m_CapacityMask;
            m_OwnsStorage = other.m_OwnsStorage;
            other.Clear();
        }
        return *this;
    }

    ~SPSCQueue() noexcept
    {
        ReleaseOwnedStorage();
    }

    void Reset()
    {
        if(m_Header == nullptr)
        {
            return;
        }

        // Reset is not concurrent: producer and consumer must both be idle.
        m_Header->Head.store(0, std::memory_order_relaxed);
        m_Header->CachedTail = 0;
        m_Header->Tail.store(0, std::memory_order_relaxed);
        m_Header->CachedHead = 0;
    }

    force_inline bool Push(const T& value)
    {
        if(m_Header == nullptr)
        {
            return false;
        }

        const uint32_t writeIndex = m_Header->Tail.load(std::memory_order_relaxed);
        const uint32_t nextWriteIndex = (writeIndex + 1) & m_CapacityMask;

        // Reload the consumer index only when the cached value suggests a full
        // queue. The successful path avoids touching the other endpoint's
        // cache line.
        if(nextWriteIndex == m_Header->CachedHead)
        {
            m_Header->CachedHead = m_Header->Head.load(std::memory_order_acquire);
            if(nextWriteIndex == m_Header->CachedHead)
            {
                return false;
            }
        }

        std::memcpy(&Storage::GetData(m_Header)[writeIndex], &value, sizeof(T));
        m_Header->Tail.store(nextWriteIndex, std::memory_order_release);
        return true;
    }

    force_inline bool Pop(T& value)
    {
        if(m_Header == nullptr)
        {
            return false;
        }

        const uint32_t readIndex = m_Header->Head.load(std::memory_order_relaxed);

        // Reload the producer index only when the cached value suggests an
        // empty queue.
        if(readIndex == m_Header->CachedTail)
        {
            m_Header->CachedTail = m_Header->Tail.load(std::memory_order_acquire);
            if(readIndex == m_Header->CachedTail)
            {
                return false;
            }
        }

        std::memcpy(&value, &Storage::GetData(m_Header)[readIndex], sizeof(T));
        m_Header->Head.store((readIndex + 1) & m_CapacityMask, std::memory_order_release);
        return true;
    }

    size_t Capacity() const noexcept
    {
        return m_Capacity;
    }

    bool Valid() const noexcept
    {
        return m_Header != nullptr;
    }

private:
    friend class SHMSPSCQueue<T>;

    SPSCQueue() noexcept = default;

    void AttachMapped(Header* header, size_t capacity) noexcept
    {
        m_Header = header;
        m_Capacity = capacity;
        m_CapacityMask = static_cast<uint32_t>(capacity - 1);
        m_OwnsStorage = false;
    }

    void Clear() noexcept
    {
        m_Header = nullptr;
        m_Capacity = 0;
        m_CapacityMask = 0;
        m_OwnsStorage = false;
    }

    void ReleaseOwnedStorage() noexcept
    {
        if(m_Header != nullptr && m_OwnsStorage)
        {
            ::operator delete(m_Header, std::align_val_t(Storage::StorageAlignment));
        }
        Clear();
    }

    Header* m_Header = nullptr;
    size_t m_Capacity = 0;
    uint32_t m_CapacityMask = 0;
    bool m_OwnsStorage = false;
};

template <class T>
class SHMSPSCQueue
{
public:
    using Queue = SPSCQueue<T>;
    using Storage = typename Queue::Storage;
    using Header = typename Queue::Header;

    SHMSPSCQueue() noexcept = default;

    SHMSPSCQueue(const SHMSPSCQueue&) = delete;
    SHMSPSCQueue& operator=(const SHMSPSCQueue&) = delete;

    SHMSPSCQueue(SHMSPSCQueue&& other) noexcept
        : m_Queue(std::move(other.m_Queue)),
          m_Mapping(other.m_Mapping),
          m_MappingBytes(other.m_MappingBytes)
    {
        other.m_Mapping = nullptr;
        other.m_MappingBytes = 0;
    }

    SHMSPSCQueue& operator=(SHMSPSCQueue&& other) noexcept
    {
        if(this != &other)
        {
            Release();
            m_Queue = std::move(other.m_Queue);
            m_Mapping = other.m_Mapping;
            m_MappingBytes = other.m_MappingBytes;
            other.m_Mapping = nullptr;
            other.m_MappingBytes = 0;
        }
        return *this;
    }

    ~SHMSPSCQueue() noexcept
    {
        Release();
    }

    static SHMSPSCQueue Create(const char* path,
                               size_t capacity) noexcept
    {
        size_t mappingBytes = 0;
        void* mapping = MapCreate(path, capacity, mappingBytes);
        if(mapping == nullptr)
        {
            return SHMSPSCQueue();
        }

        SHMSPSCQueue result;
        Header* header = reinterpret_cast<Header*>(static_cast<uint8_t*>(mapping) + QueueOffset);
        result.m_Queue.AttachMapped(header, capacity);
        result.m_Mapping = mapping;
        result.m_MappingBytes = mappingBytes;
        return result;
    }

    static SHMSPSCQueue Open(const char* path) noexcept
    {
        size_t mappingBytes = 0;
        void* mapping = MapOpen(path, mappingBytes);
        if(mapping == nullptr)
        {
            return SHMSPSCQueue();
        }

        const MappingHeader* metadata = static_cast<const MappingHeader*>(mapping);
        Header* header = reinterpret_cast<Header*>(static_cast<uint8_t*>(mapping) + QueueOffset);
        SHMSPSCQueue result;
        result.m_Queue.AttachMapped(header, static_cast<size_t>(metadata->Capacity));
        result.m_Mapping = mapping;
        result.m_MappingBytes = mappingBytes;
        return result;
    }

    static bool Remove(const char* path) noexcept
    {
        return path != nullptr && path[0] != '\0' && ::unlink(path) == 0;
    }

    bool Valid() const noexcept
    {
        return m_Queue.Valid();
    }

    Queue& Get() const noexcept
    {
        return const_cast<Queue&>(m_Queue);
    }

    Queue* operator->() const noexcept
    {
        return const_cast<Queue*>(&m_Queue);
    }

    Queue& operator*() const noexcept
    {
        return const_cast<Queue&>(m_Queue);
    }

private:
    static constexpr size_t HugePageBytes = 2ULL * 1024 * 1024;
    static constexpr uint64_t MappingMagic = 0x5350534353484D32ULL;
    static constexpr uint32_t MappingVersion = 2;
    static constexpr size_t QueueAlignment = Storage::StorageAlignment;

    struct MappingHeader
    {
        uint64_t Magic;
        uint32_t Version;
        uint32_t Reserved;
        uint64_t Capacity;
        uint64_t ElementSize;
        uint64_t QueueSize;
        uint64_t QueueOffset;
        uint64_t MappingBytes;
    };

    static constexpr size_t QueueOffset = (sizeof(MappingHeader) + QueueAlignment - 1) / QueueAlignment * QueueAlignment;
    static_assert(QueueAlignment <= HugePageBytes, "queue alignment must not exceed the huge page size");

    static bool CalculateMappingLayout(size_t capacity, size_t& requiredBytes, size_t& mappingBytes) noexcept
    {
        size_t queueBytes = 0;
        if(!Storage::CalculateLayout(capacity, queueBytes) || queueBytes > std::numeric_limits<size_t>::max() - QueueOffset)
        {
            return false;
        }

        requiredBytes = QueueOffset + queueBytes;
        if(requiredBytes > std::numeric_limits<size_t>::max() - (HugePageBytes - 1))
        {
            return false;
        }

        mappingBytes = (requiredBytes + HugePageBytes - 1) / HugePageBytes * HugePageBytes;
        return mappingBytes >= HugePageBytes && mappingBytes <= static_cast<size_t>(std::numeric_limits<off_t>::max());
    }

    static bool ValidateMapping(const void* mapping, size_t fileBytes) noexcept
    {
        if(mapping == nullptr || reinterpret_cast<uintptr_t>(mapping) % QueueAlignment != 0)
        {
            return false;
        }

        const MappingHeader* header = static_cast<const MappingHeader*>(mapping);
        size_t requiredBytes = 0;
        size_t expectedMappingBytes = 0;
        if(header->Magic != MappingMagic ||
           header->Version != MappingVersion ||
           header->Capacity == 0 ||
           header->Capacity > static_cast<uint64_t>(std::numeric_limits<size_t>::max()) ||
           header->ElementSize != sizeof(T) ||
           header->QueueSize != sizeof(Header) ||
           header->QueueOffset != QueueOffset ||
           !CalculateMappingLayout(static_cast<size_t>(header->Capacity), requiredBytes, expectedMappingBytes))
        {
            return false;
        }

        return header->MappingBytes == expectedMappingBytes && expectedMappingBytes == fileBytes;
    }

    static void* MapCreate(const char* path, size_t capacity, size_t& mappingBytes) noexcept
    {
        if(path == nullptr || path[0] == '\0')
        {
            return nullptr;
        }

        size_t requiredBytes = 0;
        if(!CalculateMappingLayout(capacity, requiredBytes, mappingBytes))
        {
            return nullptr;
        }

        void* mapping = shm_mmap(path, mappingBytes);
        if(mapping == nullptr)
        {
            return nullptr;
        }

        MappingHeader* metadata = ::new (mapping) MappingHeader();
        metadata->Magic = MappingMagic;
        metadata->Version = MappingVersion;
        metadata->Reserved = 0;
        metadata->Capacity = capacity;
        metadata->ElementSize = sizeof(T);
        metadata->QueueSize = sizeof(Header);
        metadata->QueueOffset = QueueOffset;
        metadata->MappingBytes = mappingBytes;
        Storage::Initialize(static_cast<uint8_t*>(mapping) + QueueOffset);
        return mapping;
    }

    static void* MapOpen(const char* path, size_t& mappingBytes) noexcept
    {
        if(path == nullptr || path[0] == '\0')
        {
            return nullptr;
        }

        size_t fileBytes = 0;
        void* mapping = shm_mmap_existing(path, fileBytes);
        if(mapping == nullptr)
        {
            return nullptr;
        }

        if(!ValidateMapping(mapping, fileBytes))
        {
            std::fprintf(stderr, "shared SPSC queue %s has an incompatible or corrupt layout\n", path);
            shm_munmap(mapping, fileBytes);
            return nullptr;
        }

        mappingBytes = fileBytes;
        return mapping;
    }

    void Release() noexcept
    {
        if(m_Mapping != nullptr)
        {
            shm_munmap(m_Mapping, m_MappingBytes);
            m_Mapping = nullptr;
            m_MappingBytes = 0;
        }
    }

    Queue m_Queue;
    void* m_Mapping = nullptr;
    size_t m_MappingBytes = 0;
};

}

#endif // SPSCQUEUE_HPP
