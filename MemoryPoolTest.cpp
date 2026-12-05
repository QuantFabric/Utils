#include "MemoryPool.hpp"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "MarketData.hpp"
#include "PackMessage.hpp"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include "../SHMServer/SPSCQueue.hpp"
#include "../SHMServer/SHMConnection.hpp"
#include "../SHMServer/SHMServer.hpp"

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <type_traits>

#include <sys/wait.h>
#include <unistd.h>

namespace
{

using FutureMarketData = MarketData::TFutureMarketData;
using OrderRequest = Message::TOrderRequest;
using MessageRef = PerfUtil::MessageRef;

constexpr std::uint32_t SharedBatchSize = 32;

struct RefServerConf : SHMIPC::CommonConf
{
    static constexpr std::uint32_t ShmQueueSize = 1024;
    static constexpr std::uint32_t PubChannelSize = 8;
    static constexpr bool Publish = true;
    static constexpr bool Performance = true;
};

struct RefClientConf : SHMIPC::CommonConf
{
    static constexpr std::uint32_t ShmQueueSize = 1024;
    static constexpr std::uint32_t PubChannelSize = 8;
    static constexpr bool Publish = true;
    static constexpr bool Performance = true;
};

struct PublishedRef
{
    std::uint32_t ChannelID;
    std::uint64_t TimeStamp;
    MessageRef Ref;
};

class RefServer
    : public SHMIPC::SHMServer<PublishedRef, RefServerConf>
{
public:
    bool Ready() const
    {
        return m_SharedRegion != nullptr;
    }

    bool WaitForClient(int attempts = 5000)
    {
        for (int i = 0; i < attempts; ++i)
        {
            for (std::uint16_t channel = 0;
                 channel < RefServerConf::PubChannelSize; ++channel)
            {
                if (m_AllChannel[channel].IsConnected.load(
                        std::memory_order_acquire))
                {
                    return true;
                }
            }
            usleep(1000);
        }
        return false;
    }
};

bool TestHeapSpsc()
{
    using Pool = PerfUtil::MemoryPool<FutureMarketData>;
    constexpr std::uint32_t Capacity = 1024;
    constexpr std::uint32_t MessageCount = 10;
    using RefQueue = SHMIPC::SPSCQueue<MessageRef, Capacity>;

    std::unique_ptr<Pool> pool = Pool::Create(Capacity, PerfUtil::EQueueType::SPSC);
    if (pool == nullptr)
    {
        std::fprintf(stderr, "create heap MemoryPool failed\n");
        return false;
    }

    RefQueue refQueue;
    std::thread marketThread([&] {
        for (std::uint32_t id = 0; id < MessageCount; ++id)
        {
            MessageRef ref{};
            FutureMarketData* message = nullptr;
            while ((message = pool->Allocate<FutureMarketData>(ref)) == nullptr)
            {
            }

            std::snprintf(message->Ticker, sizeof(message->Ticker), "IF%04u", id);
            message->LastTick = static_cast<int>(id);
            message->Tick = static_cast<int>(id + 1U);
            message->LastPrice = 4000.0 + static_cast<double>(id);
            message->Volume = static_cast<int>(id + 1U) * 10;
            std::printf("[marketThread] send Ticker:%s Tick:%d LastPrice:%.2f Volume:%d to ChannelID:%d SlotID:%d\n", 
                        message->Ticker, message->Tick, message->LastPrice, message->Volume, ref.ChannelID, ref.SlotID);
            while (!refQueue.Push(ref))
            {
            }
        }
    });

    bool consumed = true;
    std::thread strategyThread([&] {
        for (std::uint32_t id = 0; id < MessageCount; ++id)
        {
            MessageRef ref{};
            while (!refQueue.Pop(ref))
            {
            }

            FutureMarketData* message = pool->Get<FutureMarketData>(ref);
            if (message == nullptr || message->LastTick != static_cast<int>(id) || message->Volume != static_cast<int>(id + 1U) * 10)
            {
                std::fprintf(stderr, "[strategyThread] get market data failed\n");
                consumed = false;
                pool->Release(ref);
                continue;
            }

            if (!pool->Release(ref))
            {
                std::fprintf(stderr, "[strategyThread] release market data failed\n");
                consumed = false;
            }
            std::printf("[strategyThread] recv Ticker:%s Tick:%u LastPrice:%.2f Volume:%d from ChannelID:%d SlotID:%d\n", 
                        message->Ticker, message->Tick, message->LastPrice, message->Volume, ref.ChannelID, ref.SlotID);
        }
    });

    marketThread.join();
    strategyThread.join();

    return consumed && pool->Available(0) == Capacity;
}

bool TestHeapMultiChannel()
{
    using Pool = PerfUtil::MemoryPool<FutureMarketData, OrderRequest>;
    constexpr std::uint32_t QueueCapacity = 64;
    constexpr std::uint32_t MessageCount = 16;
    using RefQueue = SHMIPC::SPSCQueue<MessageRef, QueueCapacity>;
    const Pool::Capacities capacities{64, 64};
    const Pool::Concurrencies concurrencies{PerfUtil::EQueueType::MPMC, PerfUtil::EQueueType::SPSC};

    std::unique_ptr<Pool> pool = Pool::Create(capacities, concurrencies);
    if (pool == nullptr)
    {
        std::fprintf(stderr, "create multi-channel heap pool failed\n");
        return false;
    }

    RefQueue marketRefs;
    RefQueue orderRefs;
    bool consumed = true;

    std::thread producer([&] {
        for(std::uint32_t id = 0; id < MessageCount; ++id)
        {
            MessageRef marketRef{};
            FutureMarketData* market = nullptr;
            // 申请资源
            while ((market = pool->Allocate<FutureMarketData>(marketRef)) == nullptr);
            std::snprintf(market->Ticker, sizeof(market->Ticker), "IF%04u", id);
            market->LastTick = static_cast<int>(id);
            market->Tick = static_cast<int>(id + 1U);
            market->LastPrice = 4000.0 + static_cast<double>(id);
            market->Volume = static_cast<int>(id + 1U) * 10;
            // 写入Ref队列
            while (!marketRefs.Push(marketRef));

            MessageRef orderRef{};
            OrderRequest* order = nullptr;
            // 申请资源
            while((order = pool->Allocate<OrderRequest>(orderRef)) == nullptr);
            strncpy(order->Account, "10000", sizeof(order->Account));
            std::snprintf(order->Ticker, sizeof(order->Ticker), "IF%04u", id);
            order->Price = 4000.0 + static_cast<double>(id);
            order->OrderToken = static_cast<int>(1000 + id);
            order->Volume = static_cast<int>(id + 1U) * 10;
            order->Direction = 1;
            order->Offset = 1;
            while (!orderRefs.Push(orderRef));
        }
    });

    std::thread consumer([&] {
        for (std::uint32_t id = 0; id < MessageCount; ++id)
        {
            MessageRef marketRef;
            while (!marketRefs.Pop(marketRef));

            FutureMarketData* market = pool->Get<FutureMarketData>(marketRef);
            if (market == nullptr || market->LastTick != static_cast<int>(id) || market->Volume != static_cast<int>(id + 1U) * 10)
            {
                std::fprintf(stderr, "[consumer] get market data failed\n");
                consumed = false;
                pool->Release(marketRef);
                continue;
            }

            if (!pool->Release(marketRef))
            {
                std::fprintf(stderr, "[consumer] release market data failed\n");
                consumed = false;
            }
            std::printf("[consumer] recv Ticker:%s Tick:%d LastPrice:%.2f Volume:%d from ChannelID:%d SlotID:%d\n", 
                        market->Ticker, market->Tick, market->LastPrice, market->Volume, marketRef.ChannelID, marketRef.SlotID);

            MessageRef orderRef;
            while (!orderRefs.Pop(orderRef));

            OrderRequest* order = pool->Get<OrderRequest>(orderRef);
            if (order == nullptr)
            {
                std::fprintf(stderr, "[consumer] get market data failed\n");
                consumed = false;
                pool->Release(orderRef);
                continue;
            }

            if (!pool->Release(orderRef))
            {
                std::fprintf(stderr, "[consumer] release market data failed\n");
                consumed = false;
            }
            std::printf("[consumer] recv Account:%s Ticker:%s Price:%.2f Volume:%d from ChannelID:%d SlotID:%d\n", 
                        order->Account, order->Ticker, order->Price, order->Volume, orderRef.ChannelID, orderRef.SlotID);
        }
    });

    producer.join();
    consumer.join();

    return consumed &&
           pool->Available(0) == capacities[0] &&
           pool->Available(1) == capacities[1];
}

bool WaitForRefServer(const std::string& shmName)
{
    using Region = SHMIPC::TSharedRegion<PublishedRef, RefClientConf>;

    for (int attempt = 0; attempt < 5000; ++attempt)
    {
        Region* region = SHMIPC::shm_mmap_existing<Region>(shmName.c_str());
        if (region != nullptr)
        {
            const bool ready = region->Version.load(std::memory_order_acquire) == Region::CurrentVersion;
            SHMIPC::shm_munmap<Region>(region, 1);
            if (ready)
            {
                return true;
            }
        }
        usleep(1000);
    }
    return false;
}

int RunSharedProducer(const char* poolName, const char* serverName)
{
    using Pool = PerfUtil::SharedMemoryPool<FutureMarketData, OrderRequest>;
    const Pool::Capacities capacities{128, 64};
    const Pool::Concurrencies concurrencies{PerfUtil::EQueueType::MPMC, PerfUtil::EQueueType::SPSC};

    Pool::Remove(poolName);
    std::unique_ptr<Pool> creator = Pool::Create(poolName, capacities, concurrencies);
    if (creator == nullptr)
    {
        std::fprintf(stderr, "[producer] create pool failed\n");
        return 1;
    }

    std::array<MessageRef, SharedBatchSize> refs{};
    for (std::uint32_t id = 0; id < SharedBatchSize; ++id)
    {
        FutureMarketData* message = nullptr;
        while ((message = creator->Allocate<FutureMarketData>(
                    refs[id])) == nullptr)
        {
        }

        *message = FutureMarketData{};
        std::snprintf(
            message->Ticker, sizeof(message->Ticker),
            "IF%04u", id);
        message->LastTick = static_cast<int>(id);
        message->LastPrice = 4000.0 + static_cast<double>(id);
        message->Volume = static_cast<int>(id + 1U) * 10;
        std::printf("[producer %ld] prepare Ref ChannelID=%u SlotID=%u Ticker=%s LastTick=%d LastPrice=%.2f Volume=%d\n",
                    static_cast<long>(getpid()), refs[id].ChannelID, refs[id].SlotID, message->Ticker, message->LastTick, 
                    message->LastPrice, message->Volume);
    }

    RefServer server;
    server.Start(serverName);
    if (!server.Ready())
    {
        std::fprintf(stderr, "[producer] start Ref server failed\n");
        creator.reset();
        Pool::Remove(poolName);
        return 1;
    }

    bool success = server.WaitForClient();
    for (std::uint32_t id = 0;
         success && id < SharedBatchSize; ++id)
    {
        FutureMarketData* message =
            creator->Get<FutureMarketData>(refs[id]);
        const PublishedRef publishedRef{
            refs[id].ChannelID, 0, refs[id]};
        if (message == nullptr || !server.Push(publishedRef))
        {
            success = false;
            break;
        }
        std::printf("[producer %ld] send Ticker=%s LastTick=%d LastPrice=%.2f Volume=%d to ChannelID=%u SlotID=%u\n",
                    static_cast<long>(getpid()), message->Ticker, message->LastTick, message->LastPrice, message->Volume,
                    refs[id].ChannelID, refs[id].SlotID);
    }

    for (int attempt = 0; success && attempt < 5000; ++attempt)
    {
        if (creator->Available(0) == capacities[0])
        {
            break;
        }
        usleep(1000);
    }
    success = success && creator->Available(0) == capacities[0];
    if (success)
    {
        std::printf("[producer %ld] consumer released batch size=%u\n", static_cast<long>(getpid()), SharedBatchSize);
    }

    server.Stop();
    server.Join();
    creator.reset();
    const bool removed = Pool::Remove(poolName);
    std::fflush(stdout);
    return success && removed ? 0 : 1;
}

int RunSharedConsumer(const char* poolName, const char* serverName, const char* serverShmName)
{
    using Pool = PerfUtil::SharedMemoryPool<FutureMarketData, OrderRequest>;
    using RefClientType = SHMIPC::SHMConnection<PublishedRef, RefClientConf>;

    std::unique_ptr<Pool> consumer;
    for (int attempt = 0; attempt < 5000; ++attempt)
    {
        consumer = Pool::Open(poolName);
        if (consumer != nullptr)
        {
            break;
        }
        usleep(1000);
    }
    if (consumer == nullptr)
    {
        std::fprintf(stderr, "[consumer] open pool failed\n");
        return 1;
    }

    if (!WaitForRefServer(serverShmName))
    {
        std::fprintf(stderr, "[consumer] wait server failed\n");
        return 1;
    }

    char clientName[64];
    std::snprintf(clientName, sizeof(clientName), "MemoryPoolConsumer-%ld", static_cast<long>(getpid()));
    RefClientType client(clientName);
    client.Start(serverName);
    if (!client.IsConnected())
    {
        std::fprintf(stderr, "[consumer] connect server failed\n");
        return 1;
    }

    bool success = true;
    std::uint32_t receivedCount = 0;
    int idleAttempts = 0;
    while (success &&
           receivedCount < SharedBatchSize &&
           idleAttempts < 5000)
    {
        PublishedRef received{};
        if (!client.Pop(received))
        {
            ++idleAttempts;
            usleep(1000);
            continue;
        }

        idleAttempts = 0;
        const std::uint32_t id = receivedCount;
        const MessageRef receivedRef = received.Ref;
        FutureMarketData* remote =
            consumer->Get<FutureMarketData>(receivedRef);
        const bool valid =
            remote != nullptr &&
            remote->LastTick == static_cast<int>(id) &&
            remote->LastPrice ==
                4000.0 + static_cast<double>(id) &&
            remote->Volume ==
                static_cast<int>(id + 1U) * 10;
        if (valid)
        {
            std::printf("[consumer %ld] recv Ticker=%s LastTick=%d LastPrice=%.2f Volume=%d from ChannelID=%u SlotID=%u\n",
                        static_cast<long>(getpid()), remote->Ticker, remote->LastTick, remote->LastPrice, remote->Volume,
                        receivedRef.ChannelID, receivedRef.SlotID);
        }

        const bool released = consumer->Release(receivedRef);
        success = valid && released;
        ++receivedCount;
    }

    success = success && receivedCount == SharedBatchSize;
    if (success)
    {
        std::printf("[consumer %ld] received batch size=%u\n", static_cast<long>(getpid()), receivedCount);
    }
    else
    {
        std::fprintf(stderr, "[consumer] receive batch failed count=%u\n", receivedCount);
    }
    std::fflush(stdout);

    client.Stop();
    client.Join();
    return success ? 0 : 1;
}

bool TestSharedMemory()
{
    using Pool = PerfUtil::SharedMemoryPool<FutureMarketData, OrderRequest>;

    char poolName[128];
    char serverName[128];
    char serverShmName[160];
    const long parentPid = static_cast<long>(getpid());
    std::snprintf(poolName, sizeof(poolName), "MemoryPoolTest-%ld", parentPid);
    std::snprintf(serverName, sizeof(serverName), "MemoryPoolRefServer-%ld", parentPid);
    std::snprintf(serverShmName, sizeof(serverShmName), "/%s.shm", serverName);

    Pool::Remove(poolName);
    shm_unlink(serverShmName);
    std::fflush(nullptr);

    const pid_t producer = fork();
    if (producer < 0)
    {
        std::fprintf(stderr, "fork producer failed\n");
        return false;
    }
    if(producer == 0)
    {
        _exit(RunSharedProducer(poolName, serverName));
    }

    std::fflush(nullptr);
    const pid_t consumer = fork();
    if (consumer < 0)
    {
        std::fprintf(stderr, "fork consumer failed\n");
        int status = 0;
        waitpid(producer, &status, 0);
        Pool::Remove(poolName);
        shm_unlink(serverShmName);
        return false;
    }
    if (consumer == 0)
    {
        _exit(RunSharedConsumer(
            poolName, serverName, serverShmName));
    }

    int producerStatus = 0;
    int consumerStatus = 0;
    pid_t result = -1;
    do
    {
        result = waitpid(producer, &producerStatus, 0);
    } while (result < 0 && errno == EINTR);
    do
    {
        result = waitpid(consumer, &consumerStatus, 0);
    } while (result < 0 && errno == EINTR);

    const bool producerSucceeded = WIFEXITED(producerStatus) && WEXITSTATUS(producerStatus) == 0;
    const bool consumerSucceeded = WIFEXITED(consumerStatus) && WEXITSTATUS(consumerStatus) == 0;

    shm_unlink(serverShmName);
    Pool::Remove(poolName);
    return producerSucceeded && consumerSucceeded;
}


} // namespace

int main()
{
    if (!TestHeapSpsc())
    {
        std::fprintf(stderr, "heap SPSC test failed\n");
        return 1;
    }
    if (!TestHeapMultiChannel())
    {
        std::fprintf(stderr, "heap multi-channel test failed\n");
        return 1;
    }
    if (!TestSharedMemory())
    {
        std::fprintf(stderr, "shared memory test failed\n");
        return 1;
    }
    return 0;
}

// g++ -O2 MemoryPoolTest.cpp MemoryPool.hpp -o MemoryPoolTest
