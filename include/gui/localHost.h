#ifndef HOLDEM_GUI_LOCAL_HOST_H
#define HOLDEM_GUI_LOCAL_HOST_H

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace holdem::server {
class Server;
}

namespace holdem::gui {

// “本地”只决定服务器位置，只有创建操作拥有服务器生命周期。
// 纯值计算，无资源所有权或前置条件；可并发调用，true 表示需启动宿主。
constexpr bool startsLocalServer(bool local, bool create) {
    return local && create;
}

// 在游戏进程内启动权威服务器，供本机回环客户端和局域网客户端连接。
// 服务器线程由 Server 自己管理；本类只负责生命周期和地址展示。
class LocalHost {
public:
    LocalHost();
    ~LocalHost();

    LocalHost(const LocalHost&) = delete;
    LocalHost& operator=(const LocalHost&) = delete;

    // 优先使用 requestedPort；端口被占用时自动退回临时端口。
    bool start(std::uint16_t requestedPort = 7777,
               std::string* error = nullptr);
    void stop();

    bool running() const;
    std::uint16_t port() const;

    // 当前设备的非回环 IPv4 地址，热点接口优先，便于展示给附近玩家。
    std::vector<std::string> addresses() const;

private:
    mutable std::mutex mutex_;
    std::unique_ptr<server::Server> server_;
};

} // namespace holdem::gui

#endif
