#ifndef SPMCQUEUE_HPP
#define SPMCQUEUE_HPP

#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <sys/mman.h>
#include <sys/stat.h>
#include <type_traits>
#include <unistd.h>
#include <vector>

#include "Common.hpp"

#ifndef force_inline
#define force_inline __attribute__((__always_inline__))
#endif

namespace PerfUtil
{

template <class T>
class SPMCQueue;

template <class T>
class SHMSPMCQueue;

namespace SPMCQueueDetail
{

template <class T>
struct RuntimeStorage
{
    static constexpr size_t HugePageBytes = 2ULL * 1024 * 1024;

    struct alignas(128) Header
    {
        std::atomic<uint64_t> WriteIndex;
        uint64_t Capacity;
    };

    struct alignas(64) Slot
    {
        std::atomic<uint64_t> Sequence;
        std::aligned_storage_t<sizeof(T), alignof(T)> Data;
    };

    static constexpr size_t SlotOffset = (sizeof(Header) + alignof(Slot) - 1) / alignof(Slot) * alignof(Slot);
    static constexpr size_t StorageAlignment = alignof(Header) > alignof(Slot) ? alignof(Header) : alignof(Slot);

    static_assert(alignof(Slot) <= HugePageBytes, "T alignment must not exceed the shared memory page size");

    static constexpr uint64_t AlignUp(uint64_t value, uint64_t alignment) noexcept
    {
        return (value + alignment - 1) / alignment * alignment;
    }

    static bool CalculateLayout(size_t capacity, uint64_t& requiredBytes, uint64_t& mappingBytes) noexcept
    {
        if(capacity == 0 || capacity > static_cast<size_t>(std::numeric_limits<uint64_t>::max()))
        {
            return false;
        }

        const uint64_t slotOffset = AlignUp(sizeof(Header), alignof(Slot));
        const uint64_t slotBytes = static_cast<uint64_t>(sizeof(Slot));
        const uint64_t capacity64 = static_cast<uint64_t>(capacity);
        if(capacity64 > (std::numeric_limits<uint64_t>::max() - slotOffset) / slotBytes)
        {
            return false;
        }

        requiredBytes = slotOffset + capacity64 * slotBytes;
        if(requiredBytes > std::numeric_limits<uint64_t>::max() - (HugePageBytes - 1))
        {
            return false;
        }
        mappingBytes = AlignUp(requiredBytes, HugePageBytes);
        return mappingBytes >= HugePageBytes;
    }

    static Slot* GetSlots(Header* header) noexcept
    {
        return reinterpret_cast<Slot*>(reinterpret_cast<uint8_t*>(header) + SlotOffset);
    }

    static const Slot* GetSlots(const Header* header) noexcept
    {
        return reinterpret_cast<const Slot*>(reinterpret_cast<const uint8_t*>(header) + SlotOffset);
    }

    static void InitializeObjects(Header* memory, size_t capacity) noexcept
    {
        Header* header = ::new (memory) Header;
        header->WriteIndex.store(0, std::memory_order_relaxed);
        header->Capacity = static_cast<uint64_t>(capacity);

        Slot* slots = GetSlots(header);
        for(size_t i = 0; i < capacity; ++i)
        {
            ::new (&slots[i]) Slot();
            slots[i].Sequence.store(0, std::memory_order_relaxed);
        }
    }

    static Header* CreateOwned(size_t capacity)
    {
        uint64_t requiredBytes = 0;
        uint64_t mappingBytes = 0;
        if(!CalculateLayout(capacity, requiredBytes, mappingBytes) ||
           requiredBytes > static_cast<uint64_t>(std::numeric_limits<size_t>::max()))
        {
            throw std::invalid_argument("invalid SPMC queue capacity");
        }

        Header* memory = static_cast<Header*>(::operator new(static_cast<size_t>(requiredBytes), std::align_val_t(StorageAlignment)));
        InitializeObjects(memory, capacity);
        return memory;
    }

    static void DestroyOwned(Header* memory) noexcept
    {
        if(memory == nullptr)
        {
            return;
        }

        Slot* slots = GetSlots(memory);
        const size_t capacity = static_cast<size_t>(memory->Capacity);
        for(size_t i = 0; i < capacity; ++i)
        {
            slots[i].~Slot();
        }
        memory->~Header();
        ::operator delete(memory, std::align_val_t(StorageAlignment));
    }

    static Header* MapCreate(const char* name, size_t capacity, size_t& mappedBytes) noexcept
    {
        if(name == nullptr || name[0] == '\0')
        {
            return nullptr;
        }

        uint64_t requiredBytes = 0;
        uint64_t mappingBytes64 = 0;
        if(!CalculateLayout(capacity, requiredBytes, mappingBytes64) ||
           mappingBytes64 > static_cast<uint64_t>(std::numeric_limits<size_t>::max()) ||
           mappingBytes64 > static_cast<uint64_t>(std::numeric_limits<off_t>::max()))
        {
            return nullptr;
        }

        const size_t mappingBytes = static_cast<size_t>(mappingBytes64);
        void* memory = shm_mmap(name, mappingBytes);
        if(memory == nullptr)
        {
            return nullptr;
        }

        Header* header = static_cast<Header*>(memory);
        InitializeObjects(header, capacity);
        mappedBytes = mappingBytes;
        return header;
    }

    static Header* MapOpen(const char* name, size_t& mappedBytes) noexcept
    {
        if(name == nullptr || name[0] == '\0')
        {
            return nullptr;
        }

        size_t fileBytes = 0;
        void* memory = shm_mmap_existing(name, fileBytes);
        if(memory == nullptr)
        {
            return nullptr;
        }

        Header* header = static_cast<Header*>(memory);
        if(!ValidateHeader(*header, fileBytes))
        {
            std::fprintf(stderr, "shared queue %s has an incompatible or corrupt layout\n", name);
            shm_munmap(memory, fileBytes);
            return nullptr;
        }

        mappedBytes = fileBytes;
        return header;
    }

    static bool ValidateHeader(const Header& header, size_t fileBytes) noexcept
    {
        uint64_t requiredBytes = 0;
        uint64_t expectedMappingBytes = 0;
        if(header.Capacity == 0 ||
           header.Capacity > static_cast<uint64_t>(std::numeric_limits<size_t>::max()) ||
           !CalculateLayout(static_cast<size_t>(header.Capacity), requiredBytes, expectedMappingBytes))
        {
            return false;
        }

        return expectedMappingBytes == fileBytes;
    }
};

} // namespace SPMCQueueDetail

// 单生产者多消费者广播队列。容量在创建时指定，之后不再变化。
//
// 生产者按序列号顺序写入环形槽位；每个消费者维护独立游标。写满后覆盖最旧
// 消息，读取时通过序列标签识别尚未发布、已被覆盖或正在覆盖的槽位。
template <class T>
class SPMCQueue
{
public:
    using Storage = SPMCQueueDetail::RuntimeStorage<T>;
    using Header = typename Storage::Header;
    using Slot = typename Storage::Slot;

    static_assert(std::is_trivially_copyable<T>::value, "T must be trivially copyable");
    static_assert(std::atomic<uint64_t>::is_always_lock_free, "std::atomic<uint64_t> must be lock-free for shared memory");
    static_assert(std::atomic<uint32_t>::is_always_lock_free, "std::atomic<uint32_t> must be lock-free for shared memory");

    explicit SPMCQueue(size_t capacity)
    {
        m_Header = Storage::CreateOwned(capacity);
        m_OwnsStorage = true;
    }

    SPMCQueue(const SPMCQueue&) = delete;
    SPMCQueue& operator=(const SPMCQueue&) = delete;
    SPMCQueue(SPMCQueue&&) = delete;
    SPMCQueue& operator=(SPMCQueue&&) = delete;

    ~SPMCQueue() noexcept
    {
        if(m_OwnsStorage)
        {
            Storage::DestroyOwned(m_Header);
        }
    }

    bool Valid() const noexcept
    {
        return m_Header != nullptr;
    }

    size_t Capacity() const noexcept
    {
        return m_Header == nullptr ? 0 : static_cast<size_t>(m_Header->Capacity);
    }

    // 仅允许在生产者、消费者均停止访问时调用。
    void Reset() noexcept
    {
        if(m_Header == nullptr)
        {
            return;
        }

        Slot* slots = Storage::GetSlots(m_Header);
        const size_t capacity = Capacity();
        for(size_t i = 0; i < capacity; ++i)
        {
            slots[i].Sequence.store(0, std::memory_order_relaxed);
        }
        m_Header->WriteIndex.store(0, std::memory_order_release);
    }

    // 队列写满后覆盖最旧槽位，因此 Push 总是成功。
    force_inline bool Push(const T& value, uint64_t* sequence = nullptr) noexcept
    {
        return m_Header != nullptr && PushImpl(&value, sequence);
    }

    force_inline bool Push(const T* value, uint64_t* sequence = nullptr) noexcept
    {
        return value != nullptr && m_Header != nullptr && PushImpl(value, sequence);
    }

    bool ReadLatest(T& value, uint64_t* sequence = nullptr) const noexcept
    {
        if(m_Header == nullptr)
        {
            return false;
        }

        const uint64_t published = m_Header->WriteIndex.load(std::memory_order_acquire);
        if(published == 0)
        {
            return false;
        }

        const uint64_t latest = published - 1;
        if(!ReadSlot(latest, published, value))
        {
            return false;
        }
        if(sequence != nullptr)
        {
            *sequence = latest;
        }
        return true;
    }

    bool ReadBySequence(uint64_t sequence, T& value) const noexcept
    {
        if(m_Header == nullptr)
        {
            return false;
        }
        const uint64_t published = m_Header->WriteIndex.load(std::memory_order_acquire);
        return ReadSlot(sequence, published, value);
    }

    uint64_t WriteIndex() const noexcept
    {
        return m_Header == nullptr ? 0 : m_Header->WriteIndex.load(std::memory_order_acquire);
    }

    bool LatestIndex(uint64_t& sequence) const noexcept
    {
        if(m_Header == nullptr)
        {
            return false;
        }

        const uint64_t published = m_Header->WriteIndex.load(std::memory_order_acquire);
        if(published == 0)
        {
            return false;
        }
        sequence = published - 1;
        return true;
    }

    uint64_t RetainedCount() const noexcept
    {
        if(m_Header == nullptr)
        {
            return 0;
        }
        const uint64_t published = m_Header->WriteIndex.load(std::memory_order_acquire);
        return published < m_Header->Capacity ? published : m_Header->Capacity;
    }

    class Reader
    {
    public:
        Reader(const SPMCQueue& queue, uint64_t nextSequence) noexcept
            : m_Queue(&queue), m_NextSequence(nextSequence)
        {
        }

        uint64_t NextSequence() const noexcept
        {
            return m_NextSequence;
        }

        void Seek(uint64_t sequence) noexcept
        {
            m_NextSequence = sequence;
        }

        void SeekLatest() noexcept
        {
            m_NextSequence = m_Queue->WriteIndex();
        }

        void SeekOldest() noexcept
        {
            const uint64_t published = m_Queue->WriteIndex();
            const uint64_t capacity = m_Queue->CapacityAsUint64();
            m_NextSequence = published > capacity ? published - capacity : 0;
        }

        force_inline bool ReadNext(T& value, uint64_t* sequence = nullptr) noexcept
        {
            const uint64_t current = m_NextSequence;
            if(!m_Queue->ReadBySequence(current, value))
            {
                return false;
            }
            m_NextSequence = current + 1;
            if(sequence != nullptr)
            {
                *sequence = current;
            }
            return true;
        }

        bool ReadLatest(T& value, uint64_t* sequence = nullptr) noexcept
        {
            uint64_t latest = 0;
            if(!m_Queue->ReadLatest(value, &latest))
            {
                return false;
            }
            m_NextSequence = latest + 1;
            if(sequence != nullptr)
            {
                *sequence = latest;
            }
            return true;
        }

        bool ReadBySequence(uint64_t sequence, T& value) const noexcept
        {
            return m_Queue->ReadBySequence(sequence, value);
        }

    private:
        const SPMCQueue* m_Queue;
        uint64_t m_NextSequence;
    };

    Reader GetReader() const noexcept
    {
        return Reader(*this, WriteIndex());
    }

    Reader GetReader(uint64_t startSequence) const noexcept
    {
        return Reader(*this, startSequence);
    }

private:
    friend class SHMSPMCQueue<T>;

    SPMCQueue() noexcept = default;

    void AttachMapped(Header* header) noexcept
    {
        m_Header = header;
        m_OwnsStorage = false;
    }

    Header* DetachMapped() noexcept
    {
        Header* header = m_Header;
        m_Header = nullptr;
        m_OwnsStorage = false;
        return header;
    }

    uint64_t CapacityAsUint64() const noexcept
    {
        return m_Header == nullptr ? 0 : m_Header->Capacity;
    }

    Slot& SlotForSequence(uint64_t sequence) noexcept
    {
        return Storage::GetSlots(m_Header)[static_cast<size_t>(sequence % m_Header->Capacity)];
    }

    const Slot& SlotForSequence(uint64_t sequence) const noexcept
    {
        return Storage::GetSlots(m_Header)[static_cast<size_t>(sequence % m_Header->Capacity)];
    }

    force_inline bool ReadSlot(uint64_t sequence, uint64_t published, T& value) const noexcept
    {
        if(m_Header == nullptr || sequence >= published || published - sequence > m_Header->Capacity)
        {
            return false;
        }

        const Slot& slot = SlotForSequence(sequence);
        const uint64_t expectedTag = sequence + 1;
        if(slot.Sequence.load(std::memory_order_acquire) != expectedTag)
        {
            return false;
        }

        std::memcpy(&value, &slot.Data, sizeof(T));
        ReadBarrier();

        // 读取期间生产者可能开始覆盖槽位，二次校验可避免返回混合数据。
        return slot.Sequence.load(std::memory_order_acquire) == expectedTag;
    }

    force_inline bool PushImpl(const T* value, uint64_t* sequence) noexcept
    {
        const uint64_t current = m_Header->WriteIndex.load(std::memory_order_relaxed);
        Slot& slot = SlotForSequence(current);

        // 先使旧槽位无效，再写数据，最后发布序列标签和最新索引。
        slot.Sequence.store(0, std::memory_order_release);
        WriteBarrier();
        std::memcpy(&slot.Data, value, sizeof(T));
        slot.Sequence.store(current + 1, std::memory_order_release);
        m_Header->WriteIndex.store(current + 1, std::memory_order_release);

        if(sequence != nullptr)
        {
            *sequence = current;
        }
        return true;
    }

    // x86 的存储缓冲保证 store-store 顺序；其他架构使用完整硬件屏障。
    force_inline static void WriteBarrier() noexcept
    {
#if defined(__x86_64__) || defined(__i386__)
        std::atomic_signal_fence(std::memory_order_seq_cst);
#else
        std::atomic_thread_fence(std::memory_order_seq_cst);
#endif
    }

    force_inline static void ReadBarrier() noexcept
    {
#if defined(__x86_64__) || defined(__i386__)
        std::atomic_signal_fence(std::memory_order_seq_cst);
#else
        std::atomic_thread_fence(std::memory_order_seq_cst);
#endif
    }

    Header* m_Header = nullptr;
    bool m_OwnsStorage = false;
};

// 共享内存队列。头部随队列一起保存，因此生产者创建时记录容量，消费者 Open
// 时直接从共享内存读取容量。析构只解除当前进程的映射。
template <class T>
class SHMSPMCQueue
{
public:
    using Queue = SPMCQueue<T>;
    using Storage = SPMCQueueDetail::RuntimeStorage<T>;

    SHMSPMCQueue() noexcept = default;

    SHMSPMCQueue(const SHMSPMCQueue&) = delete;
    SHMSPMCQueue& operator=(const SHMSPMCQueue&) = delete;

    SHMSPMCQueue(SHMSPMCQueue&& other) noexcept
        : m_MappingBytes(other.m_MappingBytes)
    {
        m_Queue.AttachMapped(other.m_Queue.DetachMapped());
        other.m_MappingBytes = 0;
    }

    SHMSPMCQueue& operator=(SHMSPMCQueue&& other) noexcept
    {
        if(this != &other)
        {
            Release();
            m_Queue.AttachMapped(other.m_Queue.DetachMapped());
            m_MappingBytes = other.m_MappingBytes;
            other.m_MappingBytes = 0;
        }
        return *this;
    }

    ~SHMSPMCQueue() noexcept
    {
        Release();
    }

    static SHMSPMCQueue Create(const char* name, size_t capacity) noexcept
    {
        size_t mappingBytes = 0;
        typename Storage::Header* header = Storage::MapCreate(name, capacity, mappingBytes);
        if(header == nullptr)
        {
            return SHMSPMCQueue();
        }

        SHMSPMCQueue result;
        result.m_Queue.AttachMapped(header);
        result.m_MappingBytes = mappingBytes;
        return result;
    }

    static SHMSPMCQueue Open(const char* name) noexcept
    {
        size_t mappingBytes = 0;
        typename Storage::Header* header = Storage::MapOpen(name, mappingBytes);
        if(header == nullptr)
        {
            return SHMSPMCQueue();
        }

        SHMSPMCQueue result;
        result.m_Queue.AttachMapped(header);
        result.m_MappingBytes = mappingBytes;
        return result;
    }

    static bool Remove(const char* name) noexcept
    {
        return name != nullptr && name[0] != '\0' && unlink(name) == 0;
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
    void Release() noexcept
    {
        void* header = m_Queue.DetachMapped();
        if(header != nullptr)
        {
            shm_munmap(header, m_MappingBytes);
            m_MappingBytes = 0;
        }
    }

    Queue m_Queue;
    size_t m_MappingBytes = 0;
};

} // namespace PerfUtil

#endif // SPMCQUEUE_HPP
