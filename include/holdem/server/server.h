#ifndef HOLDEM_SERVER_SERVER_H
#define HOLDEM_SERVER_SERVER_H

#include "holdem/server/lobby.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace holdem::server {

struct ServerOptions {
    std::string bindAddress = "0.0.0.0";
    std::uint16_t port = 7777;
    LobbyOptions lobby;
    // 全局并发连接上限；超过后新连接直接关闭。
    std::size_t maxConnections = 512;
    // 未完成 hello/resume 的连接最长存活时间；0 表示不启用。
    std::chrono::milliseconds handshakeTimeout{10000};
};

struct ServerStats {
    std::size_t connections = 0;
    std::size_t sessions = 0;
    std::size_t rooms = 0;
    std::size_t residentBytes = 0;
};

class Server {
public:
    explicit Server(ServerOptions options);
    ~Server();

    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    bool start(std::string* error = nullptr);
    void stop();

    std::uint16_t port() const;
    ServerStats stats() const;
    Lobby& lobby();
    const Lobby& lobby() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace holdem::server

#endif
