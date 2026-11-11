#include "holdem/client/tcp_client_connection.h"

#include "holdem/net/frame.h"

#include <array>
#include <exception>
#include <string_view>
#include <utility>
#include <vector>

namespace holdem::client {

std::unique_ptr<TcpClientConnection> TcpClientConnection::connect(
    const std::string& host, std::uint16_t port, std::string* error) {
    auto socket = net::TcpSocket::connect(host, port, error);
    if (!socket.has_value()) return nullptr;
    return std::unique_ptr<TcpClientConnection>(
        new TcpClientConnection(std::move(*socket)));
}

TcpClientConnection::TcpClientConnection(net::TcpSocket socket)
    : socket_(std::move(socket)) {}

TcpClientConnection::~TcpClientConnection() {
    close();
}

void TcpClientConnection::start(MessageFn onMessage, CloseFn onClosed) {
    if (started_.exchange(true)) return;
    onMessage_ = std::move(onMessage);
    onClosed_ = std::move(onClosed);
    if (!socket_.valid()) {
        closed_ = true;
        if (onClosed_) onClosed_();
        return;
    }
    reader_ = std::thread([this] { readLoop(); });
}

bool TcpClientConnection::send(const protocol::Envelope& envelope) {
    if (closed_ || !socket_.valid()) return false;

    std::string frame;
    try {
        frame = net::encodeFrame(protocol::serializeEnvelope(envelope));
    } catch (const std::exception&) {
        return false;
    }

    std::lock_guard<std::mutex> lock(sendMutex_);
    if (closed_) return false;
    if (!socket_.sendAll(frame)) {
        closed_ = true;
        socket_.shutdown();
        return false;
    }
    return true;
}

void TcpClientConnection::close() {
    closed_ = true;
    socket_.shutdown();
    if (reader_.joinable()
        && reader_.get_id() != std::this_thread::get_id()) {
        reader_.join();
    }
}

bool TcpClientConnection::connected() const {
    return !closed_ && socket_.valid();
}

void TcpClientConnection::readLoop() {
    net::FrameDecoder decoder;
    std::array<char, 8192> buffer{};
    for (;;) {
        if (closed_) break;
        const std::ptrdiff_t received =
            socket_.receiveSome(buffer.data(), buffer.size());
        if (received == -2) continue;
        if (received <= 0) break;

        std::vector<std::string> payloads;
        try {
            decoder.feed(
                std::string_view(buffer.data(),
                                 static_cast<std::size_t>(received)),
                payloads);
        } catch (const net::FrameError&) {
            break;
        }

        for (const std::string& payload : payloads) {
            try {
                const protocol::Envelope envelope =
                    protocol::parseEnvelope(payload);
                if (onMessage_) onMessage_(envelope);
            } catch (const std::exception&) {
                closed_ = true;
                break;
            }
        }
        if (closed_) break;
    }

    closed_ = true;
    socket_.shutdown();
    if (onClosed_) onClosed_();
}

} // namespace holdem::client
