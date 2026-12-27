#ifndef PERFUTIL_HPP
#define PERFUTIL_HPP

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdbool.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/mman.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/types.h>
#include <mutex>
#include <atomic>
#include <cstdint>
#include <new>

#ifndef force_inline
#define force_inline __attribute__ ((__always_inline__))
#endif

// Branch Prediction
#ifdef __GNUC__

#ifndef likely
#define likely(x)    __builtin_expect(!!(x), 1)
#endif

#ifndef unlikely
#define unlikely(x)  __builtin_expect(!!(x), 0)
#endif

#else

#ifndef likely
#define likely(x)    (x)
#endif

#ifndef unlikely
#define unlikely(x)  (x)
#endif

#endif

namespace PerfUtil
{

template <class T>
class SPSCQueue
{
public:
    SPSCQueue(uint32_t size = 1024)
        : m_QueueSize(RoundPower2(size)),
          m_Head(0),
          m_Tail(0),
          m_Data(NULL)
    {
        m_Data = new T[m_QueueSize];
    }

    ~SPSCQueue()
    {
        delete[] m_Data;
        m_Data = NULL;
    }

    force_inline bool Push(const T& value)
    {
        const uint32_t tail = m_Tail.load(std::memory_order_relaxed);
        const uint32_t next =
            (tail + 1) & static_cast<uint32_t>(m_QueueSize - 1);
        if(next == m_Head.load(std::memory_order_acquire))
        {
            return false;
        }
        m_Data[tail] = value;
        m_Tail.store(next, std::memory_order_release);
        return true;
    }

    force_inline bool Push(const T *value)
    {
        const uint32_t tail = m_Tail.load(std::memory_order_relaxed);
        const uint32_t next =
            (tail + 1) & static_cast<uint32_t>(m_QueueSize - 1);
        if(next == m_Head.load(std::memory_order_acquire))
        {
            return false;
        }
        m_Data[tail] = *value;
        m_Tail.store(next, std::memory_order_release);
        return true;
    }

    force_inline bool Pop(T &value)
    {
        const uint32_t head = m_Head.load(std::memory_order_relaxed);
        if(head == m_Tail.load(std::memory_order_acquire))
        {
            return false;
        }
        value = m_Data[head];
        m_Head.store(
            (head + 1) & static_cast<uint32_t>(m_QueueSize - 1),
            std::memory_order_release);
        return true;
    }
protected:
    static size_t RoundPower2(size_t size)
    {
        size_t capacity = 1;
        while(capacity < size)
        {
            capacity <<= 1;
        }
        return capacity;
    }
private:
    alignas(128) size_t m_QueueSize;
    alignas(128) std::atomic<uint32_t> m_Head;
    alignas(128) std::atomic<uint32_t> m_Tail;
    T *m_Data;
};

template <typename T> 
class LockFreeQueue
{
public:
    explicit LockFreeQueue(size_t capacity)
        : m_Data(NULL),
          m_QueueMask(RoundPower2(capacity) - 1),
          m_QueueSize(RoundPower2(capacity)),
          m_Tail(0),
          m_Head(0)
    {
        m_Data = new QueueNode[m_QueueSize];
        for(size_t i = 0; i < m_QueueSize; ++i)
        {
            m_Data[i].sequence.store(i, std::memory_order_relaxed);
        }
    }

    ~LockFreeQueue()
    {
        const uint64_t head = m_Head.load(std::memory_order_relaxed);
        const uint64_t tail = m_Tail.load(std::memory_order_relaxed);
        if(m_QueueSize == 1 && m_Data[0].sequence.load(std::memory_order_relaxed) == 2)
        {
            Data(&m_Data[0])->~T();
        }
        for(uint64_t i = head; i != tail; ++i)
        {
            Data(&m_Data[i & m_QueueMask])->~T();
        }
        delete [] m_Data;
    }

    size_t Capacity() const 
    {
        return m_QueueSize;
    }

    size_t Size() const
    {
        if(unlikely(m_QueueSize == 1))
        {
            return m_Data[0].sequence.load(std::memory_order_acquire) == 2 ? 1 : 0;
        }
        const uint64_t head = m_Head.load(std::memory_order_acquire);
        const uint64_t tail = m_Tail.load(std::memory_order_relaxed);
        return tail - head;
    }

    bool Push(const T& data)
    {
        if(unlikely(m_QueueSize == 1))
        {
            QueueNode& node = m_Data[0];
            uint64_t state = 0;
            if(!node.sequence.compare_exchange_strong(
                    state, 1, std::memory_order_relaxed, std::memory_order_relaxed))
            {
                return false;
            }
            new (node.storage) T(data);
            node.sequence.store(2, std::memory_order_release);
            return true;
        }
        uint64_t tail = m_Tail.load(std::memory_order_relaxed);
        QueueNode* node = NULL;
        for(;;)
        {
            node = &m_Data[tail & m_QueueMask];
            const uint64_t sequence = node->sequence.load(std::memory_order_acquire);
            const int64_t difference = static_cast<int64_t>(sequence - tail);
            if(difference == 0)
            {
                if(m_Tail.compare_exchange_weak(tail, tail + 1,
                        std::memory_order_relaxed, std::memory_order_relaxed))
                {
                    break;
                }
            }
            else if(difference < 0)
            {
                return false;
            }
            else
            {
                tail = m_Tail.load(std::memory_order_relaxed);
            }
        }
        new (node->storage) T(data);
        node->sequence.store(tail + 1, std::memory_order_release);
        return true;
    }

    bool Pop(T& data)
    {
        if(unlikely(m_QueueSize == 1))
        {
            QueueNode& node = m_Data[0];
            uint64_t state = 2;
            if(!node.sequence.compare_exchange_strong(
                    state, 3, std::memory_order_acquire, std::memory_order_relaxed))
            {
                return false;
            }
            T* item = Data(&node);
            data = *item;
            item->~T();
            node.sequence.store(0, std::memory_order_release);
            return true;
        }
        uint64_t head = m_Head.load(std::memory_order_relaxed);
        QueueNode* node = NULL;
        for(;;)
        {
            node = &m_Data[head & m_QueueMask];
            const uint64_t sequence = node->sequence.load(std::memory_order_acquire);
            const int64_t difference = static_cast<int64_t>(sequence - (head + 1));
            if(difference == 0)
            {
                if(m_Head.compare_exchange_weak(head, head + 1,
                        std::memory_order_relaxed, std::memory_order_relaxed))
                {
                    break;
                }
            }
            else if(difference < 0)
            {
                return false;
            }
            else
            {
                head = m_Head.load(std::memory_order_relaxed);
            }
        }
        T* item = Data(node);
        data = *item;
        item->~T();
        node->sequence.store(head + m_QueueSize, std::memory_order_release);
        return true;
    }

protected:
    static uint64_t RoundPower2(uint64_t size)
    {
        uint64_t capacity = 1;
        while(capacity < size)
        {
            capacity <<= 1;
        }
        return capacity;
    }
    LockFreeQueue(const LockFreeQueue& other);
    LockFreeQueue& operator=(const LockFreeQueue&);
protected:
    struct alignas(64) QueueNode
    {
        std::atomic<uint64_t> sequence;
        alignas(T) unsigned char storage[sizeof(T)];
    };
    static force_inline T* Data(QueueNode* node)
    {
        return reinterpret_cast<T*>(node->storage);
    }
    alignas(128) QueueNode* m_Data;
    uint64_t m_QueueMask;
    uint64_t m_QueueSize;
    alignas(128) std::atomic<uint64_t> m_Tail;
    alignas(128) std::atomic<uint64_t> m_Head;
};


}


#endif // PERFUTIL_HPP
