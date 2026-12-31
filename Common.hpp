#ifndef COMMON_HPP
#define COMMON_HPP

#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <stdio.h>
#include <stddef.h>
#include <unistd.h>
#include <stdint.h>
#include <atomic>
#include <thread>
#include <sched.h>
#include <linux/mman.h>
#include <string_view>
#include <chrono>
#include <ctime>
#include <iostream>
#include <fstream>
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <thread>
#include <vector>
#include <string.h>
#include <dirent.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <utility>
#include <unordered_map>
#include <map>
#include <limits>
#include <mutex>
#include <iconv.h>
#include<pthread.h>
#include <fmt/format.h>

#ifndef force_inline
#define force_inline __attribute__((__always_inline__))
#endif

namespace PerfUtil{

static constexpr size_t HugePageSize = 2ULL * 1024 * 1024;

static inline size_t AlignToHugePage(size_t bytes)
{
    return (bytes + HugePageSize - 1) & ~(HugePageSize - 1);
}

static inline bool IsValidShmMappingSize(size_t bytes)
{
    return bytes != 0 &&
           bytes % HugePageSize == 0 &&
           bytes <= static_cast<size_t>(std::numeric_limits<off_t>::max());
}

static inline void* shm_mmap(const char* filename, size_t mappingBytes)
{
    if(filename == nullptr || filename[0] == '\0')
    {
        return nullptr;
    }

    if(!IsValidShmMappingSize(mappingBytes))
    {
        fprintf(stderr, "invalid shared memory mapping size: %zu\n", mappingBytes);
        fflush(stderr);
        return nullptr;
    }

    // filename 为 hugetlbfs 文件路径，例如 /dev/hugepages/market_queue
    const int fd = open(filename, O_CREAT | O_RDWR, 0666);
    if(fd == -1)
    {
        fprintf(stderr, "open %s error: %s\n", filename, strerror(errno));
        fflush(stderr);
        return nullptr;
    }

    if(ftruncate(fd, static_cast<off_t>(mappingBytes)) != 0)
    {
        fprintf(stderr, "ftruncate %s error: %s\n", filename, strerror(errno));
        fflush(stderr);
        close(fd);
        return nullptr;
    }

    void* mapping = mmap(nullptr, mappingBytes, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_HUGETLB | MAP_HUGE_2MB, fd, 0);
    const int mmapError = errno;
    close(fd);

    if(mapping == MAP_FAILED)
    {
        fprintf(stderr, "mmap %s error: %s\n", filename, strerror(mmapError));
        fflush(stderr);
        return nullptr;
    }
    return mapping;
}

template<class T>
T* shm_mmap(const char* filename) 
{
    const size_t mappingBytes = AlignToHugePage(sizeof(T));
    return static_cast<T*>(shm_mmap(filename, mappingBytes));
}

static inline void* shm_mmap_existing(const char* filename, size_t& mappingBytes)
{
    mappingBytes = 0;
    if(filename == nullptr || filename[0] == '\0')
    {
        return nullptr;
    }

    const int fd = open(filename, O_RDWR);
    if(fd == -1)
    {
        fprintf(stderr, "open %s error: %s\n", filename, strerror(errno));
        fflush(stderr);
        return nullptr;
    }

    struct stat fileStatus;
    if(fstat(fd, &fileStatus) != 0)
    {
        fprintf(stderr, "fstat %s error: %s\n", filename, strerror(errno));
        fflush(stderr);
        close(fd);
        return nullptr;
    }

    if(fileStatus.st_size <= 0 ||
       static_cast<uint64_t>(fileStatus.st_size) > static_cast<uint64_t>(std::numeric_limits<size_t>::max()) ||
       !IsValidShmMappingSize(static_cast<size_t>(fileStatus.st_size)))
    {
        fprintf(stderr, "fstat %s has invalid shared memory size: %lld\n",
                filename, static_cast<long long>(fileStatus.st_size));
        fflush(stderr);
        close(fd);
        return nullptr;
    }

    const size_t fileBytes = static_cast<size_t>(fileStatus.st_size);
    void* mapping = mmap(nullptr, fileBytes, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_HUGETLB | MAP_HUGE_2MB, fd, 0);
    const int mmapError = errno;
    close(fd);

    if(mapping == MAP_FAILED)
    {
        fprintf(stderr, "mmap %s error: %s\n", filename, strerror(mmapError));
        fflush(stderr);
        return nullptr;
    }
    mappingBytes = fileBytes;
    return mapping;
}

template<class T>
T* shm_mmap_existing(const char* filename)
{
    if(filename == nullptr || filename[0] == '\0')
    {
        return nullptr;
    }

    const size_t mappingBytes = AlignToHugePage(sizeof(T));

    const int fd = open(filename, O_RDWR);
    if(fd == -1)
    {
        fprintf(stderr, "open %s error: %s\n", filename, strerror(errno));
        fflush(stderr);
        return nullptr;
    }

    struct stat fileStatus;
    if(fstat(fd, &fileStatus) != 0)
    {
        fprintf(stderr, "fstat %s error: %s\n", filename, strerror(errno));
        fflush(stderr);
        close(fd);
        return nullptr;
    }

    if(fileStatus.st_size != static_cast<off_t>(mappingBytes))
    {
        fprintf(stderr, "fstat %s size mismatch: expected %zu, got %lld\n",
                filename, mappingBytes, static_cast<long long>(fileStatus.st_size));
        fflush(stderr);
        close(fd);
        return nullptr;
    }

    void* mapping = mmap(nullptr, mappingBytes, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_HUGETLB | MAP_HUGE_2MB, fd, 0);
    const int mmapError = errno;
    close(fd);

    if(mapping == MAP_FAILED)
    {
        fprintf(stderr, "mmap %s error: %s\n", filename, strerror(mmapError));
        fflush(stderr);
        return nullptr;
    }
    return static_cast<T*>(mapping);
}

static inline void shm_munmap(void* addr, size_t mappingBytes)
{
    if(addr != nullptr && mappingBytes != 0)
    {
        munmap(addr, mappingBytes);
    }
}

template<class T>
void shm_munmap(void* addr) 
{
    shm_munmap(addr, AlignToHugePage(sizeof(T)));
}

static inline uint64_t RDTSC() 
{
    uint32_t hi, lo;
    __asm__ __volatile__ ("rdtsc" : "=a"(lo), "=d"(hi));
    return ( (uint64_t)lo) | (((uint64_t)hi) << 32);
}

static inline uint64_t RDTSCP() 
{
    unsigned int d = 0;
    return __builtin_ia32_rdtscp(&d);
}

static inline bool IsValidPrice(double value)
{
    return std::fabs(value) <= 1e30;
}


static inline bool StartWith(std::string_view src, std::string_view head)
{
    return head.empty() ||
        (head.size() <= src.size() &&
         std::memcmp(src.data(), head.data(), head.size()) == 0);
}

static inline bool EndWith(std::string_view src, std::string_view tail)
{
    return tail.empty() ||
        (tail.size() <= src.size() &&
        std::memcmp(src.data() + src.size() - tail.size(),
                    tail.data(), tail.size()) == 0);
}

static inline bool EqualWith(std::string_view src, std::string_view dest)
{
    return src.size() == dest.size() &&
        (src.empty() || std::memcmp(src.data(), dest.data(), src.size()) == 0);
}

static inline force_inline size_t CopyToFixed(
    char *output, size_t capacity, std::string_view source)
{
    if(output == NULL || capacity == 0)
    {
        return 0;
    }
    if(capacity == 1)
    {
        output[0] = '\0';
        return 0;
    }
    const size_t length = std::min(source.size(), capacity - 1);
    if(length != 0)
    {
        memcpy(output, source.data(), length);
    }
    output[length] = '\0';
    return length;
}

template<size_t N>
static inline force_inline size_t CopyToFixed(
    char (&output)[N], std::string_view source)
{
    return CopyToFixed(output, N, source);
}

static inline force_inline size_t CopyToFixed(
    char *output, size_t capacity, const char *source, size_t sourceCapacity)
{
    if(output == NULL || capacity == 0)
    {
        return 0;
    }
    size_t sourceLength = 0;
    if(source != NULL && sourceCapacity != 0)
    {
        const void *terminator = memchr(source, '\0', sourceCapacity);
        sourceLength = terminator == NULL
            ? sourceCapacity
            : static_cast<size_t>(static_cast<const char *>(terminator) - source);
    }
    return CopyToFixed(
        output, capacity, std::string_view(source == NULL ? "" : source, sourceLength));
}

template<size_t DestinationSize, size_t SourceSize>
static inline force_inline size_t CopyToFixed(
    char (&output)[DestinationSize], const char (&source)[SourceSize])
{
    return CopyToFixed(output, DestinationSize, source, SourceSize);
}

static inline force_inline size_t ComposeFixedString(
    char *output, size_t capacity,
    std::string_view prefix, std::string_view value)
{
    if(output == NULL || capacity == 0)
    {
        return 0;
    }
    const size_t prefixLength = std::min(prefix.size(), capacity - 1);
    if(prefixLength != 0)
    {
        memcpy(output, prefix.data(), prefixLength);
    }
    if(prefixLength == capacity - 1)
    {
        output[prefixLength] = '\0';
        return prefixLength;
    }
    const size_t valueLength = std::min(
        value.size(), capacity - 1 - prefixLength);
    if(valueLength != 0)
    {
        memcpy(output + prefixLength, value.data(), valueLength);
    }
    const size_t length = prefixLength + valueLength;
    memset(output + length, 0, capacity - length);
    return length;
}

template<size_t N>
static inline force_inline size_t ComposeFixedString(
    char (&output)[N], std::string_view prefix, std::string_view value)
{
    return ComposeFixedString(output, N, prefix, value);
}

static inline force_inline size_t ComposeFixedString(
    char *output, size_t capacity, char prefix0, char prefix1,
    const char *value, size_t valueCapacity)
{
    if(output == NULL || capacity == 0)
    {
        return 0;
    }
    size_t valueLength = 0;
    if(value != NULL && valueCapacity != 0)
    {
        const void *terminator = memchr(value, '\0', valueCapacity);
        valueLength = terminator == NULL
            ? valueCapacity
            : static_cast<size_t>(static_cast<const char *>(terminator) - value);
    }
    size_t length = 0;
    if(length < capacity - 1)
    {
        output[length++] = prefix0;
    }
    if(length < capacity - 1)
    {
        output[length++] = prefix1;
    }
    const size_t copyLength = std::min(valueLength, capacity - 1 - length);
    if(copyLength != 0 && value != NULL)
    {
        memcpy(output + length, value, copyLength);
        length += copyLength;
    }
    memset(output + length, 0, capacity - length);
    return length;
}

template<size_t N, size_t SourceSize>
static inline force_inline size_t ComposeFixedString(
    char (&output)[N], char prefix0, char prefix1,
    const char (&value)[SourceSize])
{
    return ComposeFixedString(
        output, N, prefix0, prefix1, value, SourceSize);
}

template<size_t N>
static inline force_inline size_t ComposeFixedString(
    char (&output)[N], char prefix0, char prefix1,
    const char *value, size_t valueCapacity)
{
    return ComposeFixedString(
        output, N, prefix0, prefix1, value, valueCapacity);
}

static inline force_inline size_t ComposeFixedString(
    char *output, size_t capacity, std::string_view prefix,
    const char *value, size_t valueCapacity)
{
    if(value == NULL || valueCapacity == 0)
    {
        return ComposeFixedString(output, capacity, prefix, std::string_view());
    }
    const void *terminator = memchr(value, '\0', valueCapacity);
    const size_t valueLength = terminator == NULL
        ? valueCapacity
        : static_cast<size_t>(static_cast<const char *>(terminator) - value);
    return ComposeFixedString(
        output, capacity, prefix, std::string_view(value, valueLength));
}

template<size_t N, size_t SourceSize>
static inline force_inline size_t ComposeFixedString(
    char (&output)[N], std::string_view prefix, const char (&value)[SourceSize])
{
    return ComposeFixedString(output, N, prefix, value, SourceSize);
}

static inline force_inline size_t FormatUIntToFixed(
    char *output, size_t capacity, uint64_t value,
    size_t width = 0, char fill = ' ')
{
    if(output == NULL || capacity == 0)
    {
        return 0;
    }

    char digits[20];
    const std::to_chars_result result =
        std::to_chars(digits, digits + sizeof(digits), value);
    const size_t digitCount =
        static_cast<size_t>(result.ptr - digits);

    const size_t outputLimit = capacity - 1;
    const size_t writableDigits = std::min(digitCount, outputLimit);
    const size_t maxPadding = outputLimit - writableDigits;
    size_t padding = 0;
    if(digitCount <= outputLimit && width > digitCount)
    {
        padding = std::min(width - digitCount, maxPadding);
    }
    char *cursor = output;
    for(size_t i = 0; i < padding; ++i)
    {
        *cursor++ = fill;
    }
    for(size_t i = 0; i < writableDigits; ++i)
    {
        *cursor++ = digits[i];
    }
    *cursor = '\0';
    return static_cast<size_t>(cursor - output);
}

static inline force_inline size_t FormatIntToFixed(
    char *output, size_t capacity, int64_t value,
    size_t width = 0, char fill = ' ')
{
    if(output == NULL || capacity == 0)
    {
        return 0;
    }
    if(value >= 0)
    {
        return FormatUIntToFixed(
            output, capacity, static_cast<uint64_t>(value), width, fill);
    }
    if(capacity == 1)
    {
        output[0] = '\0';
        return 0;
    }
    const uint64_t magnitude =
        static_cast<uint64_t>(-(value + 1)) + 1;
    char digits[20];
    const std::to_chars_result result =
        std::to_chars(digits, digits + sizeof(digits), magnitude);
    const size_t digitCount =
        static_cast<size_t>(result.ptr - digits);

    const size_t outputLimit = capacity - 1;
    const size_t writableDigits = std::min(digitCount, outputLimit - 1);
    const size_t requiredLength = digitCount + 1;
    const size_t requestedLength = std::max(width, requiredLength);
    const size_t outputLength = std::min(requestedLength, outputLimit);
    const size_t padding = outputLength > requiredLength
        ? outputLength - requiredLength
        : 0;

    char *cursor = output;
    if(fill == ' ')
    {
        for(size_t i = 0; i < padding; ++i)
        {
            *cursor++ = fill;
        }
    }
    *cursor++ = '-';
    if(fill != ' ')
    {
        for(size_t i = 0; i < padding; ++i)
        {
            *cursor++ = fill;
        }
    }
    for(size_t i = 0; i < writableDigits; ++i)
    {
        *cursor++ = digits[i];
    }
    *cursor = '\0';
    return static_cast<size_t>(cursor - output);
}

static inline force_inline size_t FormatHexToFixed(
    char *output, size_t capacity, uint64_t value,
    bool prefix = false, size_t width = 0, char fill = ' ',
    bool uppercase = true)
{
    if(output == NULL || capacity == 0)
    {
        return 0;
    }
    const char *hex = uppercase
        ? "0123456789ABCDEF"
        : "0123456789abcdef";
    char digits[16];
    size_t digitCount = 0;
    do
    {
        digits[digitCount++] = hex[value & 0xF];
        value >>= 4;
    } while(value != 0);

    const size_t outputLimit = capacity - 1;
    const size_t prefixLength = prefix && outputLimit >= 2 ? 2 : 0;
    const size_t writableDigits = std::min(
        digitCount, outputLimit - prefixLength);
    const size_t requiredLength = prefixLength + digitCount;
    const size_t requestedLength = std::max(width, requiredLength);
    const size_t outputLength = std::min(requestedLength, outputLimit);
    const size_t padding = outputLength > requiredLength
        ? outputLength - requiredLength
        : 0;

    char *cursor = output;
    if(fill == ' ')
    {
        for(size_t i = 0; i < padding; ++i)
        {
            *cursor++ = fill;
        }
    }
    if(prefixLength != 0)
    {
        *cursor++ = '0';
        *cursor++ = uppercase ? 'X' : 'x';
    }
    if(fill != ' ')
    {
        for(size_t i = 0; i < padding; ++i)
        {
            *cursor++ = fill;
        }
    }
    for(size_t i = 0; i < writableDigits; ++i)
    {
        *cursor++ = digits[digitCount - 1 - i];
    }
    *cursor = '\0';
    return static_cast<size_t>(cursor - output);
}

template <typename T>
static inline force_inline size_t FormatToFixedN(
    char *output, size_t capacity, std::string_view format, T value)
{
    static_assert(std::is_integral<T>::value, "FormatToFixedN requires an integer");
    size_t width = 0;
    char fill = ' ';
    const size_t colon = format.find(':');
    if(colon != std::string_view::npos)
    {
        size_t position = colon + 1;
        if(position < format.size() && format[position] == '0')
        {
            fill = '0';
            ++position;
        }
        while(position < format.size() &&
              format[position] >= '0' && format[position] <= '9')
        {
            width = width * 10 + static_cast<size_t>(format[position] - '0');
            ++position;
        }
    }
    if constexpr(std::is_signed<T>::value)
    {
        return FormatIntToFixed(
            output, capacity, static_cast<int64_t>(value), width, fill);
    }
    return FormatUIntToFixed(
        output, capacity, static_cast<uint64_t>(value), width, fill);
}

template <typename... Args>
static inline force_inline size_t FormatArgsToFixed(
    char *output, size_t capacity,
    fmt::format_string<Args...> format, Args&&... args)
{
    if(output == NULL || capacity == 0)
    {
        return 0;
    }
    auto result = fmt::format_to_n(
        output, capacity - 1, format, std::forward<Args>(args)...);
    *result.out = '\0';
    return result.size;
}

static inline void RightFill(int totalWidth, char fill, std::string& src)
{
    if(totalWidth <= 0 || static_cast<size_t>(totalWidth) <= src.size())
    {
        return;
    }
    src.append(static_cast<size_t>(totalWidth) - src.size(), fill);
}

static inline void LeftFill(int totalWidth, char fill, std::string& src)
{
    if(totalWidth <= 0 || static_cast<size_t>(totalWidth) <= src.size())
    {
        return;
    }
    src.insert(0, static_cast<size_t>(totalWidth) - src.size(), fill);
}

static void Split(std::string_view src, std::string_view delimiter, std::vector<std::string> &value)
{
    value.clear();
    if(src.size() < 2)
    {
        return;
    }

    const auto appendTrimmed = [&value](std::string_view token)
    {
        while(!token.empty() && token.front() == ' ')
        {
            token.remove_prefix(1);
        }
        while(!token.empty() && token.back() == ' ')
        {
            token.remove_suffix(1);
        }

        if(token.empty())
        {
            value.emplace_back();
        }
        else
        {
            value.emplace_back(token.data(), token.size());
        }
    };

    size_t tokenStart = 0;
    size_t delimiterPosition = src.find_first_of(delimiter, tokenStart);
    while(delimiterPosition != std::string_view::npos)
    {
        if(delimiterPosition > tokenStart)
        {
            appendTrimmed(src.substr(
                tokenStart, delimiterPosition - tokenStart));
        }
        tokenStart = delimiterPosition + 1;
        delimiterPosition = src.find_first_of(delimiter, tokenStart);
    }
    const size_t tokenLength = src.size() - tokenStart;
    if(tokenLength == 0)
    {
        value.emplace_back();
    }
    else
    {
        appendTrimmed(src.substr(tokenStart, tokenLength));
    }
}


static void CreateDirectory(const char *str)
{
    mkdir(str, S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH);
}

static int CodeConvert(char *inbuf, size_t inlen, char* outbuf, size_t outlen, const char *from_charset, const char *to_charset)
{
    char **pin = &inbuf;
    char **pout = &outbuf;
    iconv_t cd = iconv_open(to_charset, from_charset);
    if (cd == (iconv_t)(-1))
        return -1;
    memset(outbuf, 0, outlen);
    if (iconv(cd,pin, &inlen, pout, &outlen) == (size_t)(-1))
    {
        iconv_close(cd);
        return -1;
    }
    if(outlen > 0)
    {
        **pout = '\0';
    }
    iconv_close(cd);
    return 0;
}

static bool ThreadBind(pthread_t thread, int cpuid)
{
    if(cpuid < 0 || cpuid >= CPU_SETSIZE)
    {
        return false;
    }
    cpu_set_t mask;
    CPU_ZERO(&mask);
    CPU_SET(cpuid, &mask);
    return pthread_setaffinity_np(thread, sizeof(mask), &mask) == 0;
}

static bool ReadDirectory(const std::string& path, std::vector<std::string>& ret)
{
    ret.clear();
    DIR* dir = opendir(path.c_str());
    if(dir == NULL)
    {
        return false;
    }

    struct dirent* ptr;
    while((ptr = readdir(dir)) != NULL)
    {
        if(DT_REG == ptr->d_type)
        {
            ret.emplace_back(ptr->d_name);
        }
    }
    closedir(dir);
    std::sort(ret.begin(), ret.end());
    return true;
}

static bool ReadFile(const std::string& path, std::vector<std::string>& ret)
{
    ret.clear();
    bool ok = true;
    FILE* fp = fopen(path.c_str(), "r");
    if (NULL != fp)
    {
        char *line = NULL;
        size_t len = 0;
        ssize_t read;
        while ((read = getline(&line, &len, fp)) != -1)
        {
            ret.emplace_back(line, static_cast<size_t>(read));
        }
        free(line);
        fclose(fp);
    }
    else
    {
        ok = false;
    }
    return ok;
}


} // namespace PerfUtil

#endif // COMMON_HPP
