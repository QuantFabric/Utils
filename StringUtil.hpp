#ifndef UTILS_STRINGUTIL_HPP
#define UTILS_STRINGUTIL_HPP

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#include <iconv.h>
#include <fmt/format.h>

#ifndef force_inline
#define force_inline __attribute__((__always_inline__))
#endif

namespace StringUtil
{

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

static void Split(
    std::string_view src, std::string_view delimiter,
    std::vector<std::string> &value)
{
    value.clear();
    if(src.size() < 2)
    {
        return;
    }

    std::string token;
    token.reserve(src.size());
    for(char character : src)
    {
        if(delimiter.find(character) != std::string_view::npos)
        {
            if(!token.empty())
            {
                const size_t first = token.find_first_not_of(' ');
                if(first == std::string::npos)
                {
                    value.emplace_back();
                }
                else
                {
                    const size_t last = token.find_last_not_of(' ');
                    value.emplace_back(token.substr(first, last - first + 1));
                }
                token.clear();
            }
        }
        else
        {
            token.push_back(character);
        }
    }

    const size_t first = token.find_first_not_of(' ');
    if(first == std::string::npos)
    {
        value.emplace_back();
    }
    else
    {
        const size_t last = token.find_last_not_of(' ');
        value.emplace_back(token.substr(first, last - first + 1));
    }
}

static inline size_t SplitView(
    std::string_view src, char delimiter,
    std::string_view *fields, size_t capacity)
{
    if(fields == NULL || capacity == 0)
    {
        return 0;
    }

    size_t count = 0;
    size_t start = 0;
    while(count < capacity)
    {
        const size_t end = src.find(delimiter, start);
        if(end == std::string_view::npos)
        {
            fields[count++] = src.substr(start);
            break;
        }
        fields[count++] = src.substr(start, end - start);
        start = end + 1;
    }
    return count;
}

static int CodeConvert(
    char *inbuf, size_t inlen, char *outbuf, size_t outlen,
    const char *from_charset, const char *to_charset)
{
    if(inbuf == NULL || outbuf == NULL || outlen == 0 ||
       from_charset == NULL || to_charset == NULL)
    {
        return -1;
    }

    memset(outbuf, 0, outlen);
    iconv_t cd = iconv_open(to_charset, from_charset);
    if(cd == (iconv_t)(-1))
    {
        return -1;
    }

    char *input = inbuf;
    char *output = outbuf;
    size_t inputLeft = inlen;
    size_t outputLeft = outlen - 1;
    size_t result = iconv(cd, &input, &inputLeft, &output, &outputLeft);
    *output = '\0';
    int closeResult = iconv_close(cd);

    if(result == (size_t)(-1) || closeResult != 0)
    {
        return -1;
    }
    return 0;
}

}

#endif // UTILS_STRINGUTIL_HPP
