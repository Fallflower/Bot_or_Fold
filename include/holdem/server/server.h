#ifndef HOLDEM_SERVER_SERVER_H
#define HOLDEM_SERVER_SERVER_H

#include "holdem/server/lobby.h"

#include <cstdint>
#include <memory>
#include <string>

namespace holdem::server {

struct ServerOptions {
    std::string bindAddress = "0.0.0.0";
    std::uint16_t port = 7777;
    LobbyOptions lobby;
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
    Lobby& lobby();
    const Lobby& lobby() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace holdem::server

#endif
