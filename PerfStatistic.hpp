#ifndef PERFSTATISTIC_HPP
#define PERFSTATISTIC_HPP

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

namespace PerfUtil
{

class PerfStatistic
{
public:
    void SetName(const std::string& name)
    {
        std::lock_guard<std::mutex> lock(m_GrowMutex);
        m_Name = name;
    }

    void Reserve(uint32_t size)
    {
        std::lock_guard<std::mutex> lock(m_GrowMutex);
        if(size > m_Capacity.load(std::memory_order_relaxed))
        {
            m_DataVec.resize(size);
            m_Capacity.store(size, std::memory_order_release);
        }
    }

    size_t Size() const
    {
        return m_Count.load(std::memory_order_acquire);
    }

    void Push(uint32_t value)
    {
        // One order thread appends while the monitor thread may snapshot in Print.
        const size_t index = m_Count.load(std::memory_order_relaxed);
        if(index < m_Capacity.load(std::memory_order_acquire))
        {
            m_DataVec[index] = value;
            m_Count.store(index + 1, std::memory_order_release);
            return;
        }
        PushSlow(value);
    }

    void Print() const
    {
        std::vector<uint32_t> samples;
        std::string name;
        {
            std::lock_guard<std::mutex> lock(m_GrowMutex);
            const size_t count = m_Count.load(std::memory_order_acquire);
            samples.assign(m_DataVec.begin(), m_DataVec.begin() + count);
            name = m_Name;
        }

        const size_t n = samples.size();
        if(n == 0)
        {
            return;
        }

        const uint32_t first = samples.front();
        double mean = 0.0;
        double sumSquared = 0.0;
        size_t count = 0;
        for(const uint32_t value : samples)
        {
            ++count;
            const double delta = static_cast<double>(value) - mean;
            mean += delta / static_cast<double>(count);
            sumSquared += delta * (static_cast<double>(value) - mean);
        }
        const double standardDeviation = std::sqrt(sumSquared / n);

        std::sort(samples.begin(), samples.end());
        printf("Perf Indicator:%s (ns)\n", name.c_str());
        printf("count: %zu\n", n);
        printf("min: %u\n", samples.front());
        printf("max: %u\n", samples.back());
        printf("first: %u\n", first);
        printf("mean: %.2f\n", mean);
        printf("median: %u\n", samples[n / 2]);
        printf("std: %.2f\n", standardDeviation);
        if(n >= 20)
        {
            printf("10%%: %u\n", samples[n * 10 / 100]);
            printf("20%%: %u\n", samples[n * 20 / 100]);
            printf("30%%: %u\n", samples[n * 30 / 100]);
            printf("40%%: %u\n", samples[n * 40 / 100]);
            printf("50%%: %u\n", samples[n * 50 / 100]);
            printf("60%%: %u\n", samples[n * 60 / 100]);
            printf("70%%: %u\n", samples[n * 70 / 100]);
            printf("75%%: %u\n", samples[n * 75 / 100]);
            printf("80%%: %u\n", samples[n * 80 / 100]);
            printf("85%%: %u\n", samples[n * 85 / 100]);
            printf("90%%: %u\n", samples[n * 90 / 100]);
            printf("95%%: %u\n", samples[n * 95 / 100]);
            printf("99%%: %u\n", samples[n * 99 / 100]);
        }
        if(n >= 1000)
        {
            printf("99.9%%: %u\n", samples[n * 999 / 1000]);
        }
        if(n >= 10000)
        {
            printf("99.99%%: %u\n", samples[n * 9999 / 10000]);
        }
    }

private:
    void PushSlow(uint32_t value)
    {
        std::lock_guard<std::mutex> lock(m_GrowMutex);
        const size_t index = m_Count.load(std::memory_order_relaxed);
        size_t capacity = m_Capacity.load(std::memory_order_relaxed);
        if(index >= capacity)
        {
            capacity = capacity == 0 ? 16 : capacity * 2;
            m_DataVec.resize(capacity);
            m_Capacity.store(capacity, std::memory_order_release);
        }
        m_DataVec[index] = value;
        m_Count.store(index + 1, std::memory_order_release);
    }

    mutable std::mutex m_GrowMutex;
    std::atomic<size_t> m_Count{0};
    std::atomic<size_t> m_Capacity{0};
    std::vector<uint32_t> m_DataVec;
    std::string m_Name;
};

}

#endif // PERFSTATISTIC_HPP
