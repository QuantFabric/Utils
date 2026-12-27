#ifndef SNAPSHOTHELPER_HPP
#define SNAPSHOTHELPER_HPP

#include <cerrno>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <fcntl.h>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <type_traits>
#include <unistd.h>
#include <vector>

namespace Utils
{

template <class T>
class SnapShotHelper
{
public:
    static_assert(std::is_trivially_copyable<T>::value,
                  "SnapShotHelper requires a trivially copyable type");
    static_assert(sizeof(T) <= static_cast<size_t>(INT_MAX),
                  "SnapShotHelper record size must fit in int");

    static bool LoadSnapShot(const std::string& binPath, std::vector<T>& items)
    {
        items.clear();
        int fd = open(binPath.c_str(), O_RDONLY | O_CREAT, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
        if(fd < 0)
        {
            return false;
        }

        int flockResult = 0;
        do
        {
            flockResult = flock(fd, LOCK_SH);
        }
        while(flockResult != 0 && errno == EINTR);

        bool result = flockResult == 0;
        struct stat status;
        uint64_t committedBytes = 0;
        const size_t recordSize = sizeof(T);

        if(result && (fstat(fd, &status) != 0 || status.st_size < 0))
        {
            result = false;
        }
        if(result)
        {
            committedBytes = static_cast<uint64_t>(status.st_size) / recordSize * recordSize;
            do
            {
                flockResult = flock(fd, LOCK_UN);
            }
            while(flockResult != 0 && errno == EINTR);
            result = flockResult == 0;
        }

        if(result)
        {
            try
            {
                uint64_t offset = 0;
                while(offset < committedBytes)
                {
                    T data = {};
                    char* current = reinterpret_cast<char*>(&data);
                    size_t remaining = recordSize;
                    off_t currentOffset = static_cast<off_t>(offset);

                    while(remaining != 0)
                    {
                        const ssize_t readBytes = pread(fd, current, remaining, currentOffset);
                        if(readBytes > 0)
                        {
                            current += readBytes;
                            currentOffset += readBytes;
                            remaining -= static_cast<size_t>(readBytes);
                        }
                        else if(readBytes < 0 && errno == EINTR)
                        {
                            continue;
                        }
                        else
                        {
                            result = false;
                            break;
                        }
                    }
                    if(!result)
                    {
                        break;
                    }
                    items.push_back(data);
                    offset += recordSize;
                }
            }
            catch(...)
            {
                close(fd);
                throw;
            }
        }

        if(close(fd) != 0)
        {
            result = false;
        }
        return result;
    }

    static int WriteData(const std::string& binPath, const T& data)
    {
        int fd = open(binPath.c_str(), O_CREAT | O_WRONLY | O_APPEND, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
        if(fd < 0)
        {
            return -1;
        }

        int flockResult = 0;
        do
        {
            flockResult = flock(fd, LOCK_EX);
        }
        while(flockResult != 0 && errno == EINTR);

        bool result = flockResult == 0;
        struct stat status;
        if(result && (fstat(fd, &status) != 0 || status.st_size < 0))
        {
            result = false;
        }

        const size_t recordSize = sizeof(T);
        off_t committedBytes = 0;
        if(result)
        {
            committedBytes = status.st_size - status.st_size % static_cast<off_t>(recordSize);

            // 进程异常退出可能留下不完整尾记录。在独占锁内先恢复到最后一
            // 条完整记录，再从该位置追加，避免后续记录永久错位。
            if(committedBytes != status.st_size && ftruncate(fd, committedBytes) != 0)
            {
                result = false;
            }
        }

        if(result)
        {
            const char* current = reinterpret_cast<const char*>(&data);
            size_t remaining = recordSize;

            while(remaining != 0)
            {
                const ssize_t written = write(fd, current, remaining);
                if(written > 0)
                {
                    current += written;
                    remaining -= static_cast<size_t>(written);
                }
                else if(written < 0 && errno == EINTR)
                {
                    continue;
                }
                else
                {
                    ftruncate(fd, committedBytes);
                    result = false;
                    break;
                }
            }
        }

        // close 同时释放仍持有的文件锁；独占锁不再单独解锁。
        if(close(fd) != 0)
        {
            result = false;
        }
        return result ? static_cast<int>(recordSize) : -1;
    }
};

} // namespace Utils

#endif // SNAPSHOTHELPER_HPP
