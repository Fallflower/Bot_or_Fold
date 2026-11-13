#ifndef HOLDEM_SERVER_SERVER_H
#define HOLDEM_SERVER_SERVER_H

#include "holdem/server/lobby.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace holdem::server {

struct ServerOptions {
    std::string bindAddress = "0.0.0.0";
    std::uint16_t port = 7777;
    LobbyOptions lobby;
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
