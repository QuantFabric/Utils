
#ifndef UTIL_HPP
#define UTIL_HPP

#include "TimeUtil.hpp"

#include <string>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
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
#include <unordered_map>
#include <map>
#include <mutex>
#include <iconv.h>
#include<pthread.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <string>


namespace Utils
{
using namespace std;


// 返回值：true = 心跳成功（连接可用），false = 超时或失败（视为断连）
static bool HeartbeatCheck(const std::string& ip, uint16_t port, int timeout_ms = 3000) 
{
    // 1. 创建 socket
    int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;

    // 2. 设为非阻塞，用 poll 控制超时
    int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        ::close(fd);
        return false;
    }

    // 3. 解析目标地址
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (::inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) != 1) {
        ::close(fd);
        return false;  // IP 格式非法
    }

    // 4. 发起非阻塞 connect
    int ret = ::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    if (ret < 0 && errno != EINPROGRESS) {
        ::close(fd);
        return false;  // 立即失败（如网络不可达）
    }

    // 5. 用 poll 等待连接完成或超时
    pollfd pfd{};
    pfd.fd = fd;
    pfd.events = POLLOUT;

    auto deadline = std::chrono::steady_clock::now() +
                    std::chrono::milliseconds(timeout_ms);

    while (true) 
    {
        auto remain = std::chrono::duration_cast<std::chrono::milliseconds>(
                          deadline - std::chrono::steady_clock::now())
                          .count();
        if (remain <= 0) 
        {
            ::close(fd);
            return false;  // 超时
        }

        int n = ::poll(&pfd, 1, static_cast<int>(remain));
        if (n < 0) {
            if (errno == EINTR) continue;  // 被信号打断，重试
            ::close(fd);
            return false;
        }
        if (n == 0) {
            ::close(fd);
            return false;  // 超时
        }
        break;  // 有事件，跳出循环检查结果
    }

    // 6. 检查 connect 是否真正成功
    int err = 0;
    socklen_t len = sizeof(err);
    if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) < 0 || err != 0) {
        ::close(fd);
        return false;  // 连接失败（如 Connection refused）
    }

    // 7. 可选：启用 TCP keepalive，检测“已建立连接”的后续断连
    int keepalive = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &keepalive, sizeof(keepalive));

    // 可选：收紧 keepalive 参数（Linux 特有）
    int idle = 30, interval = 5, count = 3;
    ::setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
    ::setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &interval, sizeof(interval));
    ::setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &count, sizeof(count));

    // 8. 心跳成功，关闭探测连接
    ::close(fd);
    return true;
}

static void CreateDirectory(const char *str)
{
    if (str == NULL)
        return;
    mkdir(str, S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH);
}

static bool ThreadBind(pthread_t thread, int cpuid)
{
    if (cpuid < 0 || cpuid >= CPU_SETSIZE)
        return false;

    cpu_set_t mask;
    CPU_ZERO(&mask);
    CPU_SET(cpuid, &mask);
    return pthread_setaffinity_np(thread, sizeof(mask), &mask) == 0;
}

static bool ReadDirectory(const std::string& path, std::vector<std::string>& ret)
{
    ret.clear();
    struct dirent* ptr;
    DIR* dir = opendir(path.c_str());
    if (dir == NULL)
        return false;

    while((ptr = readdir(dir)) != NULL)
    {
        if(DT_REG == ptr->d_type)
        {
            ret.push_back(ptr->d_name);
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
        while (getline(&line, &len, fp) != -1)
        {
            ret.push_back(line);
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

}

#endif // UTIL_HPP
