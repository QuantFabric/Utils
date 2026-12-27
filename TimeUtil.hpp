#ifndef TIMEUTIL_HPP
#define TIMEUTIL_HPP

#include <stdint.h>
#include <cstdio>
#include <string>
#include <string.h>
#include <time.h>

namespace TimeUtil
{

using namespace std;

static uint64_t GetTimeNs()
{
    struct timespec timeStamp = {0, 0};
    clock_gettime(CLOCK_REALTIME, &timeStamp);
    return static_cast<uint64_t>(timeStamp.tv_sec) * 1000000000ULL +
        static_cast<uint64_t>(timeStamp.tv_nsec);
}

static uint64_t GetTimeUs()
{
    return GetTimeNs() / 1000;
}

static uint64_t GetTimeMs()
{
    return GetTimeNs() / 1000000;
}

static unsigned long GetTimeSec()
{
    struct timespec timeStamp = {0, 0};
    clock_gettime(CLOCK_REALTIME, &timeStamp);
    return static_cast<unsigned long>(timeStamp.tv_sec);
}

static void FormatCurrentTime(
    char *buffer, size_t bufferSize, time_t current,
    const char *format, unsigned long fraction, int fractionWidth)
{
    if(buffer == NULL || bufferSize == 0 || format == NULL)
    {
        return;
    }

    buffer[0] = '\0';
    struct tm timeStamp = {};
    if(localtime_r(&current, &timeStamp) == NULL)
    {
        return;
    }

    const size_t length = strftime(buffer, bufferSize, format, &timeStamp);
    if(length == 0 || length >= bufferSize || fractionWidth <= 0)
    {
        return;
    }
    std::snprintf(
        buffer + length, bufferSize - length, ".%0*lu",
        fractionWidth, fraction);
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

static inline TimeFormatState& GetTimeFormatState()
{
    static thread_local TimeFormatState state;
    return state;
}

static inline void Write2(char *out, uint32_t value)
{
    out[0] = static_cast<char>('0' + value / 10);
    out[1] = static_cast<char>('0' + value % 10);
}

static inline void Write3(char *out, uint32_t value)
{
    out[0] = static_cast<char>('0' + value / 100);
    Write2(out + 1, value % 100);
}

static inline void Write4(char *out, uint32_t value)
{
    out[0] = static_cast<char>('0' + value / 1000);
    const uint32_t remainder = value % 1000;
    out[1] = static_cast<char>('0' + remainder / 100);
    Write2(out + 2, remainder % 100);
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

static inline TimeFormatState& PrepareTimeFormat(uint64_t ns)
{
    TimeFormatState& state = GetTimeFormatState();
    const time_t second = static_cast<time_t>(ns / 1000000000ULL);
    if(state.Second != second)
    {
        UpdateTimePrefix(state, second);
    }
    return state;
}

static inline const char *FormatTimeNs(uint64_t ns, uint32_t digits)
{
    TimeFormatState& state = PrepareTimeFormat(ns);
    memcpy(state.Buffer, state.Prefix, 19);
    state.Buffer[19] = '\0';
    if(digits == 0)
    {
        return state.Buffer;
    }

    state.Buffer[19] = '.';
    const uint32_t fraction = static_cast<uint32_t>(ns % 1000000000ULL);
    if(digits == 3)
    {
        Write3(state.Buffer + 20, fraction / 1000000);
        state.Buffer[23] = '\0';
    }
    else if(digits == 6)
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

static const char *GetCurrentTimeSec()
{
    return FormatTimeNs(GetTimeNs(), 0);
}

static int GetCurrentTodaySec()
{
    TimeFormatState& state = PrepareTimeFormat(GetTimeNs());
    const char *time = state.Prefix + 11;
    return ((time[0] - '0') * 10 + time[1] - '0') * 3600 +
        ((time[3] - '0') * 10 + time[4] - '0') * 60 +
        (time[6] - '0') * 10 + time[7] - '0';
}

static const char *GetCurrentTimeMs()
{
    return FormatTimeNs(GetTimeNs(), 3);
}

static const char *GetCurrentTimeUs()
{
    return FormatTimeNs(GetTimeNs(), 6);
}

static const char *GetCurrentTimeUs(unsigned long us)
{
    return FormatTimeNs(static_cast<uint64_t>(us) * 1000ULL, 6);
}

static const char *GetCurrentTimeNs()
{
    return FormatTimeNs(GetTimeNs(), 9);
}

static const char *GetCurrentDay()
{
    TimeFormatState& state = PrepareTimeFormat(GetTimeNs());
    memcpy(state.Buffer, state.Prefix, 10);
    state.Buffer[10] = '\0';
    return state.Buffer;
}

static const char *GetCurrentNumberDay()
{
    TimeFormatState& state = PrepareTimeFormat(GetTimeNs());
    memcpy(state.Buffer, state.Prefix, 4);
    memcpy(state.Buffer + 4, state.Prefix + 5, 2);
    memcpy(state.Buffer + 6, state.Prefix + 8, 2);
    state.Buffer[8] = '\0';
    return state.Buffer;
}

static uint64_t GetTimeStamp(const char *str)
{
    if(str == NULL)
    {
        return 0;
    }

    struct tm timeStamp = {};
    char *end = strptime(str, "%Y-%m-%d %H:%M:%S", &timeStamp);
    if(end == NULL || *end != '\0')
    {
        return 0;
    }

    timeStamp.tm_isdst = -1;
    time_t result = mktime(&timeStamp);
    return result == static_cast<time_t>(-1) ? 0 : static_cast<uint64_t>(result);
}

static inline bool IsDigit(char value)
{
    return value >= '0' && value <= '9';
}

static inline bool ParseTimeComponent(
    const char *&cursor, char delimiter, uint32_t &value)
{
    if(!IsDigit(cursor[0]))
    {
        return false;
    }
    value = static_cast<uint32_t>(*cursor - '0');
    ++cursor;
    if(IsDigit(cursor[0]))
    {
        value = value * 10 + static_cast<uint32_t>(*cursor - '0');
        ++cursor;
    }
    if(*cursor != delimiter)
    {
        return false;
    }
    ++cursor;
    return true;
}

static bool ParseTimeOfDay(const char *str, uint64_t &ns)
{
    if(str == NULL)
    {
        return false;
    }

    const char *time = strrchr(str, ' ');
    const char *cursor = time == NULL ? str : time + 1;
    uint32_t hour = 0;
    uint32_t minute = 0;
    uint32_t second = 0;
    if(!ParseTimeComponent(cursor, ':', hour) ||
       !ParseTimeComponent(cursor, ':', minute))
    {
        return false;
    }
    if(!ParseTimeComponent(cursor, '.', second) &&
       *cursor != '\0' && *cursor != ' ')
    {
        return false;
    }

    uint64_t fraction = 0;
    uint32_t fractionDigits = 0;
    while(IsDigit(*cursor))
    {
        if(fractionDigits < 9)
        {
            fraction = fraction * 10 + static_cast<uint64_t>(*cursor - '0');
            ++fractionDigits;
        }
        ++cursor;
    }
    while(fractionDigits < 9)
    {
        fraction *= 10;
        ++fractionDigits;
    }

    if(hour >= 24 || minute >= 60 || second >= 60)
    {
        return false;
    }
    ns = (static_cast<uint64_t>(hour) * 3600 +
          static_cast<uint64_t>(minute) * 60 + second) * 1000000000ULL +
        fraction;
    return true;
}

static uint64_t GetTimeStampUs(const char *str)
{
    uint64_t ns = 0;
    return ParseTimeOfDay(str, ns) ? ns / 1000 : static_cast<uint64_t>(-1);
}

static uint64_t GetTimeStampMs(const char *str)
{
    uint64_t ns = 0;
    return ParseTimeOfDay(str, ns) ? ns / 1000000 : static_cast<uint64_t>(-1);
}

static int64_t TimeDiffUs(const std::string& start, const std::string& end)
{
    uint64_t startNs = 0;
    uint64_t endNs = 0;
    if(!ParseTimeOfDay(start.c_str(), startNs) ||
       !ParseTimeOfDay(end.c_str(), endNs))
    {
        return -1;
    }
    return static_cast<int64_t>(endNs - startNs) / 1000;
}

}

#endif // TIMEUTIL_HPP
