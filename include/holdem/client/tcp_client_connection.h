#ifndef HOLDEM_CLIENT_TCP_CLIENT_CONNECTION_H
#define HOLDEM_CLIENT_TCP_CLIENT_CONNECTION_H

#include "holdem/client/connection.h"
#include "holdem/net/tcp.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace holdem::client {

class TcpClientConnection final : public IClientConnection {
public:
    static std::unique_ptr<TcpClientConnection> connect(
        const std::string& host, std::uint16_t port,
        std::string* error = nullptr);

    explicit TcpClientConnection(net::TcpSocket socket);
    ~TcpClientConnection() override;

    TcpClientConnection(const TcpClientConnection&) = delete;
    TcpClientConnection& operator=(const TcpClientConnection&) = delete;

    void start(MessageFn onMessage, CloseFn onClosed) override;
    bool send(const protocol::Envelope& envelope) override;
    void close() override;
    bool connected() const override;

private:
    void readLoop();

    net::TcpSocket socket_;
    MessageFn onMessage_;
    CloseFn onClosed_;
    std::atomic<bool> closed_{false};
    std::atomic<bool> started_{false};
    std::mutex sendMutex_;
    std::thread reader_;
};

} // namespace holdem::client

#endif
