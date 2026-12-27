#ifndef HRTIMER_HPP
#define HRTIMER_HPP

#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <time.h>

#ifndef force_inline
#define force_inline __attribute__ ((__always_inline__))
#endif

namespace TimeUtil
{

class HRTimer 
{
public:
     HRTimer()
          : m_Start(0)
          , m_BaseTSC(0)
          , m_BaseNs(0)
          , m_NsPerTscQ64(0)
          , m_NsPerTSC(1.0)
     {
          SyncTime(m_BaseTSC, m_BaseNs);
          Calibrate();
     }

     force_inline inline void Start() 
     {
          m_Start = RDTSCP();
     }

     force_inline inline uint64_t Stop() 
     {
          const uint64_t end = RDTSCP();
          const uint64_t nano = DeltaToNs(end - m_Start);
          m_Start = 0;
          return nano;
     }

     force_inline inline uint64_t GetTimeNs() const
     {
          return TSC2Ns(RDTSCP());
     }

     force_inline inline const char *GetCurrentTimeUs() const
     {
          return FormatTimeNs(GetTimeNs(), 6);
     }

     static force_inline inline const char *GetTimeNs(uint64_t ns)
     {
          return FormatTimeNs(ns, 9);
     }

     static force_inline inline const char *GetTimeUs(uint64_t ns)
     {
          return FormatTimeNs(ns, 6);
     }

     double GetCPUHZ() const
     {
          return 1.0e9 / m_NsPerTSC;
     }
protected:
     static force_inline inline uint64_t RDTSC() 
     {
          uint32_t hi;
          uint32_t lo;
          __asm__ __volatile__ ("rdtsc" : "=a"(lo), "=d"(hi));
          return static_cast<uint64_t>(lo) | (static_cast<uint64_t>(hi) << 32);
     }

     static force_inline inline uint64_t RDTSCP() 
     {
          unsigned int d = 0;
          return __builtin_ia32_rdtscp(&d);
     }

     force_inline inline uint64_t TSC2Ns(uint64_t cycles) const
     {
          return m_BaseNs + DeltaToNs(cycles - m_BaseTSC);
     }

     force_inline inline uint64_t DeltaToNs(uint64_t cycles) const
     {
          return static_cast<uint64_t>(
               (static_cast<__uint128_t>(cycles) * m_NsPerTscQ64) >> 64);
     }

     static void SleepNs(uint64_t ns)
     {
          struct timespec request;
          request.tv_sec = ns / 1000000000ULL;
          request.tv_nsec = ns % 1000000000ULL;
          struct timespec remaining;
          while(clock_nanosleep(CLOCK_MONOTONIC, 0, &request, &remaining) == EINTR)
          {
               request = remaining;
          }
     }

     static force_inline inline uint64_t GetCurrentTimeNs()
     {
          struct timespec timeStamp = {0, 0};
          clock_gettime(CLOCK_REALTIME, &timeStamp); 
          return static_cast<uint64_t>(timeStamp.tv_sec) * 1000000000ULL +
               static_cast<uint64_t>(timeStamp.tv_nsec);
     }

     void SyncTime(uint64_t& tsc, uint64_t& ns) 
     {
          const int N = 10;
          uint64_t TSCArray[N+1];
          uint64_t NSArray[N+1];

          TSCArray[0] = RDTSCP();
          for(int i = 1; i <= N; i++) 
          {
               NSArray[i] = GetCurrentTimeNs();
               TSCArray[i] = RDTSCP();
          }

          int best = 1;
          for(int i = 2; i <= N; i++) 
          {
               if(TSCArray[i] - TSCArray[i-1] < TSCArray[best] - TSCArray[best-1]) 
                    best = i;
          }
          tsc = (TSCArray[best] + TSCArray[best-1]) >> 1;
          ns = NSArray[best];
     }

     force_inline inline void Calibrate(uint64_t min_wait_ns = 20 * 1000 * 1000) 
     {
          SleepNs(min_wait_ns);
          uint64_t delayed_tsc;
          uint64_t delayed_ns;
          SyncTime(delayed_tsc, delayed_ns);

          const uint64_t elapsed_tsc = delayed_tsc - m_BaseTSC;
          const uint64_t elapsed_ns = delayed_ns - m_BaseNs;
          if(elapsed_tsc != 0)
          {
               m_NsPerTSC = static_cast<double>(elapsed_ns) / elapsed_tsc;
               m_NsPerTscQ64 = static_cast<uint64_t>(
                    (static_cast<__uint128_t>(elapsed_ns) << 64) / elapsed_tsc);
          }
     }

     struct TimeFormatState
     {
          TimeFormatState()
               : Second(static_cast<time_t>(-1))
               , Prefix()
               , Buffer()
          {
          }

          time_t Second;
          char Prefix[20];
          char Buffer[32];
     };

     static TimeFormatState& GetTimeFormatState()
     {
          static thread_local TimeFormatState state;
          return state;
     }

     static force_inline inline void Write2(char *out, uint32_t value)
     {
          out[0] = static_cast<char>('0' + value / 10);
          out[1] = static_cast<char>('0' + value % 10);
     }

     static force_inline inline void Write3(char *out, uint32_t value)
     {
          out[0] = static_cast<char>('0' + value / 100);
          const uint32_t remainder = value % 100;
          Write2(out + 1, remainder);
     }

     static force_inline inline void Write4(char *out, uint32_t value)
     {
          out[0] = static_cast<char>('0' + value / 1000);
          const uint32_t remainder = value % 1000;
          out[1] = static_cast<char>('0' + remainder / 100);
          const uint32_t tail = remainder % 100;
          Write2(out + 2, tail);
     }

     static __attribute__((noinline)) void UpdateTimePrefix(
          TimeFormatState& state, time_t second)
     {
          struct tm timeStamp;
          if(localtime_r(&second, &timeStamp) == NULL)
          {
               return;
          }

          char *prefix = state.Prefix;
          Write4(prefix, static_cast<uint32_t>(timeStamp.tm_year + 1900));
          prefix[4] = '-';
          Write2(prefix + 5, static_cast<uint32_t>(timeStamp.tm_mon + 1));
          prefix[7] = '-';
          Write2(prefix + 8, static_cast<uint32_t>(timeStamp.tm_mday));
          prefix[10] = ' ';
          Write2(prefix + 11, static_cast<uint32_t>(timeStamp.tm_hour));
          prefix[13] = ':';
          Write2(prefix + 14, static_cast<uint32_t>(timeStamp.tm_min));
          prefix[16] = ':';
          Write2(prefix + 17, static_cast<uint32_t>(timeStamp.tm_sec));
          prefix[19] = '\0';
          state.Second = second;
     }

     static force_inline inline const char *FormatTimeNs(uint64_t ns, uint32_t digits)
     {
          TimeFormatState& state = GetTimeFormatState();
          const uint64_t seconds = ns / 1000000000ULL;
          const time_t second = static_cast<time_t>(seconds);
          if(state.Second != second)
          {
               UpdateTimePrefix(state, second);
          }

          memcpy(state.Buffer, state.Prefix, 19);
          state.Buffer[19] = '.';
          const uint32_t fraction = static_cast<uint32_t>(ns % 1000000000ULL);
          if(digits == 6)
          {
               const uint32_t microseconds = fraction / 1000;
               Write3(state.Buffer + 20, microseconds / 1000);
               Write3(state.Buffer + 23, microseconds % 1000);
               state.Buffer[26] = '\0';
          }
          else
          {
               Write3(state.Buffer + 20, fraction / 1000000);
               Write3(state.Buffer + 23, (fraction / 1000) % 1000);
               Write3(state.Buffer + 26, fraction % 1000);
               state.Buffer[29] = '\0';
          }
          return state.Buffer;
     }
protected:
    alignas(64) uint64_t m_Start;
    alignas(64) uint64_t m_BaseTSC;
    uint64_t m_BaseNs;
    uint64_t m_NsPerTscQ64;
    double m_NsPerTSC;
};

}

#endif // HRTIMER_HPP
