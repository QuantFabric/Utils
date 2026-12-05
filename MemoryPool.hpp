#ifndef MEMORYPOOL_HPP
#define MEMORYPOOL_HPP

#include <array>
#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <type_traits>
#include <utility>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>


namespace PerfUtil
{

// 每个通道内部空闲槽位队列的并发模型。
enum class EQueueType : std::uint32_t
{
    SPSC = 0,
    MPMC = 1,
};

// 进程间稳定的消息引用，只记录通道 ID 和槽位 ID。
// mmap 在不同进程中的虚拟地址可能不同，因此外部队列不能传递 T*；
// 消费者通过 Get<T>() 或 Visit() 将 MessageRef 转换为当前进程内的 T*。
struct MessageRef
{
    std::uint32_t ChannelID;
    std::uint32_t SlotID;
};

constexpr bool operator==(const MessageRef& lhs, const MessageRef& rhs) noexcept
{
    return lhs.ChannelID == rhs.ChannelID && lhs.SlotID == rhs.SlotID;
}

constexpr bool operator!=(const MessageRef& lhs, const MessageRef& rhs) noexcept
{
    return !(lhs == rhs);
}

template <typename T>
struct MemoryPoolAlwaysFalse : std::false_type
{
};

template <typename... Types>
struct MemoryPoolContains;

template <typename T>
struct MemoryPoolContains<T> : std::false_type
{
};

template <typename T, typename First, typename... Rest>
struct MemoryPoolContains<T, First, Rest...>
    : std::conditional<std::is_same<T, First>::value,
                      std::true_type,
                      MemoryPoolContains<T, Rest...>>::type
{
};

template <typename... Types>
struct MemoryPoolAllUnique;

template <>
struct MemoryPoolAllUnique<> : std::true_type
{
};

template <typename First, typename... Rest>
struct MemoryPoolAllUnique<First, Rest...>
    : std::conditional<MemoryPoolContains<First, Rest...>::value,
                      std::false_type,
                      MemoryPoolAllUnique<Rest...>>::type
{
};

template <typename T>
struct MemoryPoolIsMessage
    : std::integral_constant<
          bool, std::is_trivial<T>::value &&
                    std::is_standard_layout<T>::value>
{
};

template <typename... Types>
struct MemoryPoolAreMessages;

template <>
struct MemoryPoolAreMessages<> : std::true_type
{
};

template <typename First, typename... Rest>
struct MemoryPoolAreMessages<First, Rest...>
    : std::conditional<MemoryPoolIsMessage<First>::value,
                      MemoryPoolAreMessages<Rest...>,
                      std::false_type>::type
{
};

template <std::size_t Index, typename... Types>
struct MemoryPoolTypeAt;

template <typename First, typename... Rest>
struct MemoryPoolTypeAt<0, First, Rest...>
{
    using Type = First;
};

template <std::size_t Index, typename First, typename... Rest>
struct MemoryPoolTypeAt<Index, First, Rest...>
    : MemoryPoolTypeAt<Index - 1, Rest...>
{
};

template <typename T, typename... Types>
struct MemoryPoolTypeIndex;

template <typename T>
struct MemoryPoolTypeIndex<T>
{
    static_assert(MemoryPoolAlwaysFalse<T>::value,
                  "message type is not present in MemoryPool");
};

template <typename T, typename... Rest>
struct MemoryPoolTypeIndex<T, T, Rest...>
    : std::integral_constant<std::size_t, 0>
{
};

template <typename T, typename First, typename... Rest>
struct MemoryPoolTypeIndex<T, First, Rest...>
    : std::integral_constant<
          std::size_t, 1 + MemoryPoolTypeIndex<T, Rest...>::value>
{
};

// 堆内存池和共享内存池共享的通道布局、空闲队列及访问逻辑。
// 该类只管理映射内的池结构，不负责分配或释放映射本身。
template <typename... MessageTypes>
class MemoryPoolCore
{
    static_assert(sizeof...(MessageTypes) > 0,
                  "MemoryPool requires at least one message type");
    static_assert(MemoryPoolAreMessages<MessageTypes...>::value,
                  "MemoryPool messages must be trivial standard-layout PODs");
    static_assert(MemoryPoolAllUnique<MessageTypes...>::value,
                  "each MemoryPool message type must name one unique channel");
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free,
                  "MemoryPool requires lock-free std::atomic<uint64_t>");

public:
    using ChannelId = std::uint32_t;
    using SlotId = std::uint32_t;
    using Capacities = std::array<std::size_t, sizeof...(MessageTypes)>;
    using Concurrencies = std::array<EQueueType, sizeof...(MessageTypes)>;

    static constexpr std::size_t ChannelCount = sizeof...(MessageTypes);
    static constexpr ChannelId InvalidChannel = std::numeric_limits<ChannelId>::max();
    static constexpr SlotId InvalidSlot = std::numeric_limits<SlotId>::max();

    template <std::size_t Channel>
    using MessageAt = typename MemoryPoolTypeAt<Channel, MessageTypes...>::Type;

    template <typename Message>
    static constexpr ChannelId ChannelOf = static_cast<ChannelId>(MemoryPoolTypeIndex<Message, MessageTypes...>::value);

    bool Valid() const noexcept
    {
        return m_Valid;
    }

    EQueueType Concurrency() const noexcept
    {
        return m_Concurrencies[0];
    }

    EQueueType Concurrency(ChannelId channel) const noexcept
    {
        if (!m_Valid || channel >= ChannelCount)
        {
            return EQueueType::SPSC;
        }
        return m_Concurrencies[channel];
    }

    std::size_t Capacity(ChannelId channel) const noexcept
    {
        if (!m_Valid || channel >= ChannelCount)
        {
            return 0;
        }
        return m_Channels[channel].Capacity;
    }

    std::size_t Available(ChannelId channel) const noexcept
    {
        if (!m_Valid || channel >= ChannelCount)
        {
            return 0;
        }

        const ChannelView& view = m_Channels[channel];
        std::uint64_t head = 0;
        std::uint64_t tail = 0;
        if (view.Concurrency == EQueueType::SPSC)
        {
            const auto* queue = static_cast<const SPSCQueueHeader*>(view.Queue);
            head = queue->Head.load(std::memory_order_acquire);
            tail = queue->Tail.load(std::memory_order_acquire);
        }
        else
        {
            const auto* queue = static_cast<const MPMCQueueHeader*>(view.Queue);
            head = queue->Head.load(std::memory_order_acquire);
            tail = queue->Tail.load(std::memory_order_acquire);
        }

        const std::uint64_t available = tail >= head ? tail - head : 0;
        return static_cast<std::size_t>(available > view.Capacity ? view.Capacity : available);
    }

    std::size_t TotalAvailable() const noexcept
    {
        if (!m_Valid)
        {
            return 0;
        }

        std::size_t result = 0;
        for (ChannelId channel = 0; channel < ChannelCount; ++channel)
        {
            result += Available(channel);
        }
        return result;
    }

    template <typename Message>
    Message* Allocate(MessageRef& ref) noexcept
    {
        const ChannelId channel = ChannelOf<Message>;
        void* object = AllocateByChannel(channel, ref);
        return static_cast<Message*>(object);
    }

    template <std::size_t Channel>
    MessageAt<Channel>* Allocate(MessageRef& ref) noexcept
    {
        static_assert(Channel < ChannelCount, "MemoryPool channel index is out of range");
        void* object = AllocateByChannel(static_cast<ChannelId>(Channel), ref);
        return static_cast<MessageAt<Channel>*>(object);
    }

    template <typename Message>
    Message* Get(const MessageRef& ref) noexcept
    {
        if (ref.ChannelID != ChannelOf<Message>)
        {
            return nullptr;
        }
        return static_cast<Message*>(GetRaw(ref));
    }

    template <std::size_t Channel>
    MessageAt<Channel>* Get(const MessageRef& ref) noexcept
    {
        static_assert(Channel < ChannelCount, "MemoryPool channel index is out of range");
        if (ref.ChannelID != Channel)
        {
            return nullptr;
        }
        return static_cast<MessageAt<Channel>*>(GetRaw(ref));
    }

    void* GetRaw(const MessageRef& ref) noexcept
    {
        if (!m_Valid || ref.ChannelID >= ChannelCount)
        {
            return nullptr;
        }

        const ChannelView& view = m_Channels[ref.ChannelID];
        if (ref.SlotID >= view.Capacity)
        {
            return nullptr;
        }
        return view.Data + static_cast<std::size_t>(ref.SlotID) * view.SlotStride;
    }

    template <typename Visitor>
    bool Visit(const MessageRef& ref, Visitor&& visitor)
    {
        if (!m_Valid)
        {
            return false;
        }
        return VisitImpl(ref, visitor, std::index_sequence_for<MessageTypes...>{});
    }

    bool Release(const MessageRef& ref) noexcept
    {
        if (!m_Valid || ref.ChannelID >= ChannelCount)
        {
            return false;
        }

        ChannelView& view = m_Channels[ref.ChannelID];
        if (ref.SlotID >= view.Capacity)
        {
            return false;
        }

        if (view.Concurrency == EQueueType::SPSC)
        {
            return SPSCPush(view, ref.SlotID);
        }
        return MPMCPush(view, ref.SlotID);
    }

protected:
    static constexpr std::size_t CacheLineSize = 128;
    static constexpr std::size_t QueueCellSize = 64;
    static constexpr std::uint32_t Version = 0xFF02;
    static constexpr std::uint32_t MixedConcurrency = std::numeric_limits<std::uint32_t>::max();
    static constexpr std::size_t MaxCapacity = std::size_t{1} << 31;

    struct alignas(CacheLineSize) ChannelHeader
    {
        std::uint64_t Capacity{0};
        std::uint32_t Concurrency{0};
        std::uint32_t Padding{0};
        std::uint64_t SlotSize{0};
        std::uint64_t SlotAlignment{0};
        std::uint64_t TypeHash{0};
        std::uint64_t QueueOffset{0};
        std::uint64_t QueueEntriesOffset{0};
        std::uint64_t DataOffset{0};
    };

    struct alignas(CacheLineSize) PoolHeader
    {
        std::atomic<std::uint64_t> Ready{0};
        std::uint32_t Version{0};
        std::uint32_t Concurrency{0};
        std::uint64_t ChannelCountValue{0};
        std::uint64_t SchemaHash{0};
        std::uint64_t TotalSize{0};
        std::array<ChannelHeader, ChannelCount> Channels{};
    };

    struct alignas(CacheLineSize) SPSCQueueHeader
    {
        std::atomic<std::uint64_t> Head{0};
        std::uint64_t CachedTail{0};
        std::atomic<std::uint64_t> Tail{0};
        std::uint64_t CachedHead{0};
    };

    struct alignas(CacheLineSize) MPMCQueueHeader
    {
        std::atomic<std::uint64_t> Head{0};
        std::atomic<std::uint64_t> Tail{0};
    };

    struct alignas(QueueCellSize) MPMCCell
    {
        std::atomic<std::uint64_t> Sequence{0};
        SlotId Id{0};
        std::uint32_t Padding{0};
    };

    struct ChannelLayout
    {
        std::size_t QueueOffset = 0;
        std::size_t QueueEntriesOffset = 0;
        std::size_t DataOffset = 0;
    };

    struct LayoutInfo
    {
        std::array<ChannelLayout, ChannelCount> Channels{};
        std::size_t TotalSize = 0;
    };

    MemoryPoolCore() noexcept = default;
    ~MemoryPoolCore() noexcept = default;

    MemoryPoolCore(const MemoryPoolCore&) = delete;
    MemoryPoolCore& operator=(const MemoryPoolCore&) = delete;
    MemoryPoolCore(MemoryPoolCore&&) = delete;
    MemoryPoolCore& operator=(MemoryPoolCore&&) = delete;

    static Capacities MakeUniformCapacities(std::size_t capacityPerChannel) noexcept
    {
        Capacities capacities{};
        for (std::size_t& capacity : capacities)
        {
            capacity = capacityPerChannel;
        }
        return capacities;
    }

    static Concurrencies MakeUniformConcurrencies(EQueueType concurrency) noexcept
    {
        Concurrencies concurrencies{};
        for (EQueueType& value : concurrencies)
        {
            value = concurrency;
        }
        return concurrencies;
    }

    static std::size_t PageSize() noexcept
    {
        const long pageSize = sysconf(_SC_PAGESIZE);
        return pageSize > 0 ? static_cast<std::size_t>(pageSize) : 0;
    }

    static bool ComputeLayout(const Capacities& capacities, const Concurrencies& concurrencies, LayoutInfo& layout) noexcept
    {
        return ComputeLayoutImpl(capacities, concurrencies, layout, std::index_sequence_for<MessageTypes...>{});
    }

    static bool InitializeMapping(void* mapping, const LayoutInfo& layout, const Capacities& capacities, const Concurrencies& concurrencies) noexcept
    {
        auto* header = new(mapping) PoolHeader;
        header->Version = Version;
        header->Concurrency = static_cast<std::uint32_t>(concurrencies[0]);
        for (std::size_t channel = 1; channel < ChannelCount; ++channel)
        {
            if (concurrencies[channel] != concurrencies[0])
            {
                header->Concurrency = MixedConcurrency;
                break;
            }
        }
        header->ChannelCountValue = ChannelCount;
        header->SchemaHash = ComputeSchemaHash(concurrencies);
        header->TotalSize = layout.TotalSize;
        header->Ready.store(0, std::memory_order_relaxed);

        if (!InitializeChannels(mapping, layout, capacities, concurrencies, header, std::index_sequence_for<MessageTypes...>{}))
        {
            return false;
        }

        header->Ready.store(1, std::memory_order_release);
        return true;
    }

    static bool ValidateMapping(void* mapping, std::size_t mappingBytes, Capacities& capacities, Concurrencies& concurrencies, LayoutInfo& layout) noexcept
    {
        if (mappingBytes < sizeof(PoolHeader))
        {
            return false;
        }

        const auto* header = static_cast<const PoolHeader*>(mapping);
        if (header->Ready.load(std::memory_order_acquire) != 1 ||
            header->Version != Version ||
            header->ChannelCountValue != ChannelCount)
        {
            return false;
        }
        if (header->Concurrency != MixedConcurrency &&
            header->Concurrency > static_cast<std::uint32_t>(EQueueType::MPMC))
        {
            return false;
        }

        if (!ValidateChannelHeaders(*header, std::index_sequence_for<MessageTypes...>{}))
        {
            return false;
        }

        for (std::size_t channel = 0; channel < ChannelCount; ++channel)
        {
            capacities[channel] = static_cast<std::size_t>(header->Channels[channel].Capacity);
            concurrencies[channel] = static_cast<EQueueType>(header->Channels[channel].Concurrency);
        }

        if (header->SchemaHash != ComputeSchemaHash(concurrencies) ||
            !ComputeLayout(capacities, concurrencies, layout) ||
            header->TotalSize != layout.TotalSize ||
            mappingBytes != layout.TotalSize)
        {
            return false;
        }

        bool offsetsValid = true;
        bool isMixed = false;
        for (std::size_t channel = 0; channel < ChannelCount; ++channel)
        {
            const ChannelHeader& channelHeader = header->Channels[channel];
            const ChannelLayout& channelLayout = layout.Channels[channel];
            isMixed = isMixed || concurrencies[channel] != concurrencies[0];
            offsetsValid = offsetsValid && 
                channelHeader.QueueOffset == channelLayout.QueueOffset &&
                channelHeader.QueueEntriesOffset == channelLayout.QueueEntriesOffset &&
                channelHeader.DataOffset == channelLayout.DataOffset;
        }
        const bool poolConcurrencyValid =
            (isMixed && header->Concurrency == MixedConcurrency) ||
            (!isMixed && header->Concurrency == static_cast<std::uint32_t>(concurrencies[0]));
        return offsetsValid && poolConcurrencyValid;
    }

    void ConfigureMapping(void* mapping, const LayoutInfo& layout, const Capacities& capacities, const Concurrencies& concurrencies) noexcept
    {
        m_Mapping = mapping;
        m_MappingBytes = layout.TotalSize;

        auto* base = static_cast<std::byte*>(mapping);
        for (ChannelId channel = 0; channel < ChannelCount; ++channel)
        {
            const ChannelLayout& channelLayout = layout.Channels[channel];
            ChannelView& view = m_Channels[channel];
            view.Queue = base + channelLayout.QueueOffset;
            view.QueueEntries = base + channelLayout.QueueEntriesOffset;
            view.Data = base + channelLayout.DataOffset;
            view.Capacity = capacities[channel];
            view.Mask = view.Capacity - 1;
            view.PowerOfTwo = IsPowerOfTwo(view.Capacity);
            view.Concurrency = concurrencies[channel];
        }
        ConfigureChannelStrides(std::index_sequence_for<MessageTypes...>{});

        m_Concurrencies = concurrencies;
        m_Valid = true;
    }

    void ResetMapping() noexcept
    {
        m_Mapping = nullptr;
        m_MappingBytes = 0;
        m_Channels = {};
        m_Concurrencies = {};
        m_Valid = false;
    }

private:
    struct ChannelView
    {
        void* Queue = nullptr;
        void* QueueEntries = nullptr;
        std::byte* Data = nullptr;
        std::size_t Capacity = 0;
        std::size_t Mask = 0;
        std::size_t SlotStride = 0;
        bool PowerOfTwo = false;
        EQueueType Concurrency = EQueueType::SPSC;
    };

    void* AllocateByChannel(
        ChannelId channel, MessageRef& ref) noexcept
    {
        if (!m_Valid || channel >= ChannelCount)
        {
            return nullptr;
        }

        ChannelView& view = m_Channels[channel];
        SlotId slot = 0;
        const bool allocated = view.Concurrency == EQueueType::SPSC ? SPSCPop(view, slot) : MPMCPop(view, slot);
        if (!allocated)
        {
            return nullptr;
        }

        ref.ChannelID = channel;
        ref.SlotID = slot;
        return view.Data + static_cast<std::size_t>(slot) * view.SlotStride;
    }

    template <typename Visitor, std::size_t... Channels>
    bool VisitImpl(const MessageRef& ref, Visitor& visitor, std::index_sequence<Channels...>)
    {
        return (VisitOne<Channels>(ref, visitor) || ...);
    }

    template <std::size_t... Channels>
    void ConfigureChannelStrides(std::index_sequence<Channels...>) noexcept
    {
        ((m_Channels[Channels].SlotStride = sizeof(MessageAt<Channels>)), ...);
    }

    template <std::size_t Channel, typename Visitor>
    bool VisitOne(const MessageRef& ref, Visitor& visitor)
    {
        if (ref.ChannelID != Channel)
        {
            return false;
        }

        MessageAt<Channel>* message = Get<Channel>(ref);
        if (message == nullptr)
        {
            return false;
        }
        visitor(*message);
        return true;
    }

    static bool IsPowerOfTwo(std::size_t value) noexcept
    {
        return value != 0 && (value & (value - 1)) == 0;
    }

    static bool CheckedAdd(std::size_t lhs, std::size_t rhs, std::size_t& result) noexcept
    {
        if (lhs > std::numeric_limits<std::size_t>::max() - rhs)
        {
            return false;
        }
        result = lhs + rhs;
        return true;
    }

    static bool CheckedMultiply(std::size_t lhs, std::size_t rhs, std::size_t& result) noexcept
    {
        if (lhs != 0 && rhs > std::numeric_limits<std::size_t>::max() / lhs)
        {
            return false;
        }
        result = lhs * rhs;
        return true;
    }

    static bool AlignUp(std::size_t value, std::size_t alignment, std::size_t& result) noexcept
    {
        if (alignment == 0 || !IsPowerOfTwo(alignment))
        {
            return false;
        }
        if (value > std::numeric_limits<std::size_t>::max() - (alignment - 1))
        {
            return false;
        }
        result = (value + alignment - 1) & ~(alignment - 1);
        return true;
    }

    template <typename Message>
    static std::size_t DataAlignment() noexcept
    {
        const std::size_t pageSize = PageSize();
        if (pageSize == 0 || alignof(Message) > pageSize)
        {
            return 0;
        }
        return alignof(Message) > CacheLineSize ? alignof(Message) : CacheLineSize;
    }

    template <typename Message>
    static std::uint64_t ComputeTypeHash() noexcept
    {
        const char* typeName = __PRETTY_FUNCTION__;
        std::uint64_t hash = 14695981039346656037ULL;
        while (*typeName != '\0')
        {
            hash ^= static_cast<unsigned char>(*typeName++);
            hash *= 1099511628211ULL;
        }
        hash ^= static_cast<std::uint64_t>(sizeof(Message));
        hash *= 1099511628211ULL;
        hash ^= static_cast<std::uint64_t>(alignof(Message));
        return hash;
    }

    static void HashCombine(std::uint64_t& hash, std::uint64_t value) noexcept
    {
        hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6) + (hash >> 2);
    }

    static std::uint64_t ComputeSchemaHash(const Concurrencies& concurrencies) noexcept
    {
        std::uint64_t hash = 14695981039346656037ULL;
        HashCombine(hash, static_cast<std::uint64_t>(ChannelCount));
        (void)std::initializer_list<std::uint64_t>{
            (HashCombine(hash, ComputeTypeHash<MessageTypes>()), std::uint64_t{0})...};
        (void)std::initializer_list<std::uint64_t>{
            (HashCombine(hash, static_cast<std::uint64_t>(concurrencies[ChannelOf<MessageTypes>])), std::uint64_t{0})...};
        return hash;
    }

    template <std::size_t Channel>
    static bool ComputeChannelLayout(const Capacities& capacities, EQueueType concurrency, std::size_t& offset, ChannelLayout& layout) noexcept
    {
        using Message = MessageAt<Channel>;

        const std::size_t capacity = capacities[Channel];
        const std::size_t dataAlignment = DataAlignment<Message>();
        if (capacity == 0 || capacity > MaxCapacity || dataAlignment == 0)
        {
            return false;
        }

        std::size_t queueOffset = 0;
        if (!AlignUp(offset, CacheLineSize, queueOffset))
        {
            return false;
        }

        const std::size_t queueHeaderSize = concurrency == EQueueType::SPSC ? sizeof(SPSCQueueHeader) : sizeof(MPMCQueueHeader);
        std::size_t queueEnd = 0;
        if (!CheckedAdd(queueOffset, queueHeaderSize, queueEnd))
        {
            return false;
        }

        const std::size_t entriesAlignment = concurrency == EQueueType::SPSC ? alignof(SlotId) : alignof(MPMCCell);
        std::size_t entriesOffset = 0;
        if (!AlignUp(queueEnd, entriesAlignment, entriesOffset))
        {
            return false;
        }

        const std::size_t entrySize = concurrency == EQueueType::SPSC ? sizeof(SlotId) : sizeof(MPMCCell);
        std::size_t entriesSize = 0;
        std::size_t entriesEnd = 0;
        if (!CheckedMultiply(capacity, entrySize, entriesSize) || !CheckedAdd(entriesOffset, entriesSize, entriesEnd))
        {
            return false;
        }

        std::size_t dataOffset = 0;
        if (!AlignUp(entriesEnd, dataAlignment, dataOffset))
        {
            return false;
        }

        std::size_t dataSize = 0;
        std::size_t channelEnd = 0;
        if (!CheckedMultiply(capacity, sizeof(Message), dataSize) || !CheckedAdd(dataOffset, dataSize, channelEnd))
        {
            return false;
        }

        layout.QueueOffset = queueOffset;
        layout.QueueEntriesOffset = entriesOffset;
        layout.DataOffset = dataOffset;
        offset = channelEnd;
        return true;
    }

    template <std::size_t... Channels>
    static bool ComputeLayoutImpl(const Capacities& capacities, const Concurrencies& concurrencies, LayoutInfo& layout, std::index_sequence<Channels...>) noexcept
    {
        for (EQueueType concurrency : concurrencies)
        {
            if (concurrency != EQueueType::SPSC && concurrency != EQueueType::MPMC)
            {
                return false;
            }
        }

        const std::size_t pageSize = PageSize();
        if (pageSize == 0)
        {
            return false;
        }

        std::size_t offset = 0;
        if (!AlignUp(sizeof(PoolHeader), CacheLineSize, offset))
        {
            return false;
        }

        bool valid = true;
        ((valid = valid && ComputeChannelLayout<Channels>(capacities, concurrencies[Channels], offset, layout.Channels[Channels])), ...);
        if (!valid)
        {
            return false;
        }

        return AlignUp(offset, pageSize, layout.TotalSize);
    }

    template <std::size_t Channel>
    static bool InitializeChannel(void* mapping, const LayoutInfo& layout, const Capacities& capacities, EQueueType concurrency, PoolHeader* header) noexcept
    {
        using Message = MessageAt<Channel>;

        auto* base = static_cast<std::byte*>(mapping);
        const ChannelLayout& channelLayout = layout.Channels[Channel];
        void* queueAddress = base + channelLayout.QueueOffset;
        void* entriesAddress = base + channelLayout.QueueEntriesOffset;
        auto* data = reinterpret_cast<Message*>( base + channelLayout.DataOffset);
        const std::size_t capacity = capacities[Channel];

        if (concurrency == EQueueType::SPSC)
        {
            auto* queue = new(queueAddress) SPSCQueueHeader;
            queue->Head.store(0, std::memory_order_relaxed);
            queue->Tail.store(capacity, std::memory_order_relaxed);
            queue->CachedHead = 0;
            queue->CachedTail = capacity;

            auto* slots = static_cast<SlotId*>(entriesAddress);
            for (std::size_t i = 0; i < capacity; ++i)
            {
                new(&slots[i]) SlotId(static_cast<SlotId>(i));
            }
        }
        else
        {
            auto* queue = new(queueAddress) MPMCQueueHeader;
            queue->Head.store(0, std::memory_order_relaxed);
            queue->Tail.store(capacity, std::memory_order_relaxed);

            auto* cells = static_cast<MPMCCell*>(entriesAddress);
            for (std::size_t i = 0; i < capacity; ++i)
            {
                new(&cells[i]) MPMCCell;
                cells[i].Sequence.store(static_cast<std::uint64_t>(i + 1), std::memory_order_relaxed);
                cells[i].Id = static_cast<SlotId>(i);
                cells[i].Padding = 0;
            }
        }

        for (std::size_t i = 0; i < capacity; ++i)
        {
            new(data + i) Message;
        }

        ChannelHeader& channelHeader = header->Channels[Channel];
        channelHeader.Capacity = capacity;
        channelHeader.Concurrency = static_cast<std::uint32_t>(concurrency);
        channelHeader.Padding = 0;
        channelHeader.SlotSize = sizeof(Message);
        channelHeader.SlotAlignment = alignof(Message);
        channelHeader.TypeHash = ComputeTypeHash<Message>();
        channelHeader.QueueOffset = channelLayout.QueueOffset;
        channelHeader.QueueEntriesOffset = channelLayout.QueueEntriesOffset;
        channelHeader.DataOffset = channelLayout.DataOffset;
        return true;
    }

    template <std::size_t... Channels>
    static bool InitializeChannels(
        void* mapping, const LayoutInfo& layout,
        const Capacities& capacities,
        const Concurrencies& concurrencies,
        PoolHeader* header,
        std::index_sequence<Channels...>) noexcept
    {
        bool valid = true;
        ((valid = valid && InitializeChannel<Channels>(mapping, layout, capacities, concurrencies[Channels], header)), ...);
        return valid;
    }

    template <std::size_t Channel>
    static bool ValidateChannelHeader(const ChannelHeader& actual) noexcept
    {
        using Message = MessageAt<Channel>;
        return actual.Capacity > 0 &&
               actual.Capacity <= MaxCapacity &&
               actual.Concurrency <= static_cast<std::uint32_t>(EQueueType::MPMC) &&
               actual.SlotSize == sizeof(Message) &&
               actual.SlotAlignment == alignof(Message) &&
               actual.TypeHash == ComputeTypeHash<Message>();
    }

    template <std::size_t... Channels>
    static bool ValidateChannelHeaders(const PoolHeader& header, std::index_sequence<Channels...>) noexcept
    {
        bool valid = true;
        ((valid = valid && ValidateChannelHeader<Channels>(header.Channels[Channels])), ...);
        return valid;
    }

    static std::size_t RingIndex(const ChannelView& view, std::uint64_t position) noexcept
    {
        return view.PowerOfTwo ? static_cast<std::size_t>(position) & view.Mask : static_cast<std::size_t>(position % view.Capacity);
    }

    static bool SPSCPop(ChannelView& view, SlotId& slot) noexcept
    {
        auto* queue = static_cast<SPSCQueueHeader*>(view.Queue);
        const std::uint64_t head = queue->Head.load(std::memory_order_relaxed);
        if (head == queue->CachedTail)
        {
            queue->CachedTail = queue->Tail.load(std::memory_order_acquire);
            if (head == queue->CachedTail)
            {
                return false;
            }
        }

        const auto* slots = static_cast<const SlotId*>(view.QueueEntries);
        slot = slots[RingIndex(view, head)];
        queue->Head.store(head + 1, std::memory_order_release);
        return true;
    }

    static bool SPSCPush(
        ChannelView& view, SlotId slot) noexcept
    {
        auto* queue = static_cast<SPSCQueueHeader*>(view.Queue);
        const std::uint64_t tail = queue->Tail.load(std::memory_order_relaxed);
        if (tail - queue->CachedHead >= view.Capacity)
        {
            queue->CachedHead = queue->Head.load(std::memory_order_acquire);
            if (tail - queue->CachedHead >= view.Capacity)
            {
                return false;
            }
        }

        auto* slots = static_cast<SlotId*>(view.QueueEntries);
        slots[RingIndex(view, tail)] = slot;
        queue->Tail.store(tail + 1, std::memory_order_release);
        return true;
    }

    static bool MPMCPop(ChannelView& view, SlotId& slot) noexcept
    {
        auto* queue = static_cast<MPMCQueueHeader*>(view.Queue);
        auto* cells = static_cast<MPMCCell*>(view.QueueEntries);
        std::uint64_t head = queue->Head.load(std::memory_order_relaxed);

        for (;;)
        {
            MPMCCell* cell = &cells[RingIndex(view, head)];
            const std::uint64_t sequence = cell->Sequence.load(std::memory_order_acquire);
            const std::int64_t difference = static_cast<std::int64_t>(sequence) - static_cast<std::int64_t>(head + 1);
            if (difference == 0)
            {
                if (queue->Head.compare_exchange_weak(head, head + 1, std::memory_order_relaxed, std::memory_order_relaxed))
                {
                    slot = cell->Id;
                    cell->Sequence.store(head + view.Capacity, std::memory_order_release);
                    return true;
                }
            }
            else if (difference < 0)
            {
                return false;
            }
            else
            {
                head = queue->Head.load(std::memory_order_relaxed);
            }
        }
    }

    static bool MPMCPush(ChannelView& view, SlotId slot) noexcept
    {
        auto* queue = static_cast<MPMCQueueHeader*>(view.Queue);
        auto* cells = static_cast<MPMCCell*>(view.QueueEntries);
        std::uint64_t tail = queue->Tail.load(std::memory_order_relaxed);

        for (;;)
        {
            MPMCCell* cell = &cells[RingIndex(view, tail)];
            const std::uint64_t sequence = cell->Sequence.load(std::memory_order_acquire);
            const std::int64_t difference = static_cast<std::int64_t>(sequence) - static_cast<std::int64_t>(tail);
            if (difference == 0)
            {
                if (queue->Tail.compare_exchange_weak(tail, tail + 1, std::memory_order_relaxed, std::memory_order_relaxed))
                {
                    cell->Id = slot;
                    cell->Sequence.store(tail + 1, std::memory_order_release);
                    return true;
                }
            }
            else if (difference < 0)
            {
                CpuRelax();
                tail = queue->Tail.load(std::memory_order_acquire);
            }
            else
            {
                tail = queue->Tail.load(std::memory_order_relaxed);
            }
        }
    }

    static void CpuRelax() noexcept
    {
#if defined(__x86_64__) || defined(__i386__)
        asm volatile("pause" : : : "memory");
#endif
    }

    void* m_Mapping = nullptr;
    std::size_t m_MappingBytes = 0;
    std::array<ChannelView, ChannelCount> m_Channels{};
    Concurrencies m_Concurrencies{};
    bool m_Valid = false;
};

// 固定容量、多通道的进程内堆内存对象池。
//
// 每个 POD 消息类型对应一个独立通道，每个通道分别保存对象数据区和
// SPSC/MPMC 空闲槽位队列。内存池不拥有消息队列：生产者完整写入消息后
// 将 MessageRef 推入外部队列，消费者使用后调用 Release() 归还槽位。
//
//   using Pool = PerfUtil::MemoryPool<Tick, Order>;
//   auto pool = Pool::Create(
//       {1024, 512},
//       {EQueueType::MPMC, EQueueType::SPSC});
template <typename... MessageTypes>
class MemoryPool final
    : private MemoryPoolCore<MessageTypes...>
{
    using Base = MemoryPoolCore<MessageTypes...>;

    static_assert(sizeof...(MessageTypes) > 0, "MemoryPool requires at least one message type");
    static_assert(MemoryPoolAreMessages<MessageTypes...>::value, "MemoryPool messages must be trivial standard-layout PODs");
    static_assert(MemoryPoolAllUnique<MessageTypes...>::value, "each MemoryPool message type must name one unique channel");

public:
    using typename Base::Capacities;
    using typename Base::ChannelId;
    using typename Base::Concurrencies;
    using typename Base::SlotId;

    static constexpr std::size_t ChannelCount = Base::ChannelCount;
    static constexpr ChannelId InvalidChannel = std::numeric_limits<ChannelId>::max();
    static constexpr SlotId InvalidSlot = std::numeric_limits<SlotId>::max();

    template <std::size_t Channel>
    using MessageAt = typename MemoryPoolTypeAt<Channel, MessageTypes...>::Type;

    template <typename Message>
    static constexpr ChannelId ChannelOf = static_cast<ChannelId>(MemoryPoolTypeIndex<Message, MessageTypes...>::value);

    // 创建堆内存池：同一个容量和并发模型应用到所有通道。
    static std::unique_ptr<MemoryPool> Create(std::size_t capacityPerChannel, EQueueType concurrency) noexcept
    {
        return Create(Base::MakeUniformCapacities(capacityPerChannel), Base::MakeUniformConcurrencies(concurrency));
    }

    // 创建堆内存池：容量按模板类型顺序指定。
    static std::unique_ptr<MemoryPool> Create(const Capacities& capacities, EQueueType concurrency) noexcept
    {
        return Create(capacities, Base::MakeUniformConcurrencies(concurrency));
    }

    // 创建堆内存池：容量和并发模型均按模板类型顺序指定。
    static std::unique_ptr<MemoryPool> Create(const Capacities& capacities, const Concurrencies& concurrencies) noexcept
    {
        MemoryPool* pool = new(std::nothrow) MemoryPool();
        if (pool == nullptr)
        {
            return nullptr;
        }

        if (!pool->CreateImpl(capacities, concurrencies))
        {
            delete pool;
            return nullptr;
        }
        return std::unique_ptr<MemoryPool>(pool);
    }

    ~MemoryPool() noexcept
    {
        ReleaseMapping();
    }

    MemoryPool(const MemoryPool&) = delete;
    MemoryPool& operator=(const MemoryPool&) = delete;
    MemoryPool(MemoryPool&&) = delete;
    MemoryPool& operator=(MemoryPool&&) = delete;

    using Base::Allocate;
    using Base::Available;
    using Base::Capacity;
    using Base::Concurrency;
    using Base::Get;
    using Base::GetRaw;
    using Base::Release;
    using Base::TotalAvailable;
    using Base::Valid;
    using Base::Visit;

private:
    MemoryPool() noexcept = default;

    bool CreateImpl(const Capacities& capacities, const Concurrencies& concurrencies) noexcept
    {
        typename Base::LayoutInfo layout;
        if (!Base::ComputeLayout(capacities, concurrencies, layout))
        {
            return false;
        }

        const std::size_t pageSize = Base::PageSize();
        if (pageSize == 0)
        {
            return false;
        }

        void* mapping = nullptr;
        if (posix_memalign(&mapping, pageSize, layout.TotalSize) != 0)
        {
            return false;
        }

        if (!Base::InitializeMapping(mapping, layout, capacities, concurrencies))
        {
            std::free(mapping);
            return false;
        }

        Base::ConfigureMapping(mapping, layout, capacities, concurrencies);
        m_Mapping = mapping;
#ifdef MADV_HUGEPAGE
        madvise(mapping, layout.TotalSize, MADV_HUGEPAGE);
#endif
        return true;
    }

    void ReleaseMapping() noexcept
    {
        if (m_Mapping != nullptr)
        {
            std::free(m_Mapping);
            m_Mapping = nullptr;
        }
        Base::ResetMapping();
    }

    void* m_Mapping = nullptr;
};


// 固定容量、多通道的 POSIX 共享内存对象池。
//
// 创建端：
//   using Pool = PerfUtil::SharedMemoryPool<Tick, Order>;
//   auto pool = Pool::Create(
//       "market", {1024, 512}, EQueueType::MPMC);
//
// 挂载端：
//   auto pool = Pool::Open("market");
//
// 共享内存中只保存相对 offset。Open() 会验证消息类型、容量、并发模型和
// 所有通道偏移，再把 offset 转换为当前进程内的地址。创建者析构时只解除
// 当前映射，共享内存名称通过 Remove() 显式删除。
template <typename... MessageTypes>
class SharedMemoryPool final : private MemoryPoolCore<MessageTypes...>
{
    using Base = MemoryPoolCore<MessageTypes...>;

    static_assert(sizeof...(MessageTypes) > 0, "SharedMemoryPool requires at least one message type");
    static_assert(MemoryPoolAreMessages<MessageTypes...>::value, "SharedMemoryPool messages must be trivial standard-layout PODs");
    static_assert(MemoryPoolAllUnique<MessageTypes...>::value, "each SharedMemoryPool message type must name one unique channel");

public:
    using typename Base::Capacities;
    using typename Base::ChannelId;
    using typename Base::Concurrencies;
    using typename Base::SlotId;

    static constexpr std::size_t ChannelCount = Base::ChannelCount;
    static constexpr ChannelId InvalidChannel = std::numeric_limits<ChannelId>::max();
    static constexpr SlotId InvalidSlot = std::numeric_limits<SlotId>::max();

    template <std::size_t Channel>
    using MessageAt = typename MemoryPoolTypeAt<Channel, MessageTypes...>::Type;

    template <typename Message>
    static constexpr ChannelId ChannelOf = static_cast<ChannelId>(MemoryPoolTypeIndex<Message, MessageTypes...>::value);

    // 创建共享内存池：同一个容量和并发模型应用到所有通道。
    static std::unique_ptr<SharedMemoryPool> Create(const char* name, std::size_t capacityPerChannel, EQueueType concurrency) noexcept
    {
        return Create(name, Base::MakeUniformCapacities(capacityPerChannel), Base::MakeUniformConcurrencies(concurrency));
    }

    // 创建共享内存池：容量按模板类型顺序指定。
    static std::unique_ptr<SharedMemoryPool> Create(const char* name, const Capacities& capacities, EQueueType concurrency) noexcept
    {
        return Create(name, capacities, Base::MakeUniformConcurrencies(concurrency));
    }

    // 创建共享内存池：容量和并发模型均按模板类型顺序指定。
    // 名字已存在时返回 nullptr。
    static std::unique_ptr<SharedMemoryPool> Create(const char* name, const Capacities& capacities, const Concurrencies& concurrencies) noexcept
    {
        std::string sharedName;
        if (!NormalizeSharedName(name, sharedName))
        {
            return nullptr;
        }

        SharedMemoryPool* pool = new(std::nothrow) SharedMemoryPool();
        if (pool == nullptr)
        {
            return nullptr;
        }

        if (!pool->CreateImpl(sharedName.c_str(), capacities, concurrencies))
        {
            delete pool;
            return nullptr;
        }
        return std::unique_ptr<SharedMemoryPool>(pool);
    }

    // 将已有共享内存池映射到当前进程。Schema 不匹配时返回 nullptr。
    static std::unique_ptr<SharedMemoryPool> Open(const char* name) noexcept
    {
        std::string sharedName;
        if (!NormalizeSharedName(name, sharedName))
        {
            return nullptr;
        }

        SharedMemoryPool* pool = new(std::nothrow) SharedMemoryPool();
        if (pool == nullptr)
        {
            return nullptr;
        }

        if (!pool->OpenImpl(sharedName.c_str()))
        {
            delete pool;
            return nullptr;
        }
        return std::unique_ptr<SharedMemoryPool>(pool);
    }

    // shm_unlink 只删除共享内存名称，已经完成 mmap 的进程仍可继续使用。
    static bool Remove(const char* name) noexcept
    {
        std::string sharedName;
        if (!NormalizeSharedName(name, sharedName))
        {
            return false;
        }
        return shm_unlink(sharedName.c_str()) == 0;
    }

    ~SharedMemoryPool() noexcept
    {
        ReleaseMapping();
    }

    SharedMemoryPool(const SharedMemoryPool&) = delete;
    SharedMemoryPool& operator=(const SharedMemoryPool&) = delete;
    SharedMemoryPool(SharedMemoryPool&&) = delete;
    SharedMemoryPool& operator=(SharedMemoryPool&&) = delete;

    using Base::Allocate;
    using Base::Available;
    using Base::Capacity;
    using Base::Concurrency;
    using Base::Get;
    using Base::GetRaw;
    using Base::Release;
    using Base::TotalAvailable;
    using Base::Valid;
    using Base::Visit;

private:
    SharedMemoryPool() noexcept = default;

    bool CreateImpl(const char* name, const Capacities& capacities, const Concurrencies& concurrencies) noexcept
    {
        typename Base::LayoutInfo layout;
        if (!Base::ComputeLayout(capacities, concurrencies, layout))
        {
            return false;
        }
        if (static_cast<std::uint64_t>(layout.TotalSize) > static_cast<std::uint64_t>(std::numeric_limits<off_t>::max()))
        {
            return false;
        }

        const int fd = shm_open(name, O_CREAT | O_EXCL | O_RDWR, S_IRUSR | S_IWUSR);
        if (fd < 0)
        {
            return false;
        }

        if (ftruncate(fd, static_cast<off_t>(layout.TotalSize)) != 0)
        {
            close(fd);
            shm_unlink(name);
            return false;
        }

        int mapFlags = MAP_SHARED;
#ifdef MAP_POPULATE
        mapFlags |= MAP_POPULATE;
#endif
        void* mapping = mmap(nullptr, layout.TotalSize, PROT_READ | PROT_WRITE, mapFlags, fd, 0);
        close(fd);
        if (mapping == MAP_FAILED)
        {
            shm_unlink(name);
            return false;
        }

        if (!Base::InitializeMapping(mapping, layout, capacities, concurrencies))
        {
            munmap(mapping, layout.TotalSize);
            shm_unlink(name);
            return false;
        }

        Base::ConfigureMapping(mapping, layout, capacities, concurrencies);
        m_Mapping = mapping;
        m_MappingBytes = layout.TotalSize;
#ifdef MADV_HUGEPAGE
        madvise(
            mapping, layout.TotalSize, MADV_HUGEPAGE);
#endif
        return true;
    }

    bool OpenImpl(const char* name) noexcept
    {
        const int fd = shm_open(name, O_RDWR, S_IRUSR | S_IWUSR);
        if (fd < 0)
        {
            return false;
        }

        struct stat status;
        if (fstat(fd, &status) != 0 || status.st_size <= 0)
        {
            close(fd);
            return false;
        }
        if (static_cast<std::uint64_t>(status.st_size) > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))
        {
            close(fd);
            return false;
        }

        const std::size_t mappingBytes = static_cast<std::size_t>(status.st_size);
        int mapFlags = MAP_SHARED;
#ifdef MAP_POPULATE
        mapFlags |= MAP_POPULATE;
#endif
        void* mapping = mmap(nullptr, mappingBytes, PROT_READ | PROT_WRITE, mapFlags, fd, 0);
        close(fd);
        if (mapping == MAP_FAILED)
        {
            return false;
        }

        Capacities capacities{};
        Concurrencies concurrencies{};
        typename Base::LayoutInfo layout;
        if (!Base::ValidateMapping(mapping, mappingBytes, capacities, concurrencies, layout))
        {
            munmap(mapping, mappingBytes);
            return false;
        }

        Base::ConfigureMapping(mapping, layout, capacities, concurrencies);
        m_Mapping = mapping;
        m_MappingBytes = mappingBytes;
#ifdef MADV_HUGEPAGE
        madvise(
            mapping, mappingBytes, MADV_HUGEPAGE);
#endif
        return true;
    }

    void ReleaseMapping() noexcept
    {
        if (m_Mapping != nullptr)
        {
            munmap(m_Mapping, m_MappingBytes);
            m_Mapping = nullptr;
            m_MappingBytes = 0;
        }
        Base::ResetMapping();
    }

    static bool NormalizeSharedName(const char* name, std::string& normalized) noexcept
    {
        if (name == nullptr || name[0] == '\0')
        {
            return false;
        }

        try
        {
            if (name[0] == '/')
            {
                normalized.assign(name);
            }
            else
            {
                normalized.assign(1, '/');
                normalized.append(name);
            }
        }
        catch (...)
        {
            return false;
        }
        return normalized.size() > 1;
    }

    void* m_Mapping = nullptr;
    std::size_t m_MappingBytes = 0;
};

} // namespace PerfUtil

#endif // MEMORYPOOL_HPP
