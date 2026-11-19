#include "holdem/net/tcp.h"
#include "holdem/server/server.h"

#include <cassert>
#include <chrono>
#include <memory>
#include <string>
#include <thread>

namespace {

using namespace holdem;
using namespace holdem::server;
using namespace std::chrono_literals;

bool closesWithin(net::TcpSocket& socket,
                  std::chrono::milliseconds timeout) {
    assert(socket.setReceiveTimeout(50ms));
    char buffer[64];
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        const std::ptrdiff_t received =
            socket.receiveSome(buffer, sizeof(buffer));
        if (received == 0) return true;
        if (received == -2) continue;
        if (received < 0) {
            std::this_thread::sleep_for(10ms);
        }
    }
    return false;
}

} // namespace

int main() {
    ServerOptions options;
    options.bindAddress = "127.0.0.1";
    options.port = 0;
    options.maxConnections = 1;
    options.handshakeTimeout = 300ms;

    Server server(std::move(options));
    std::string error;
    assert(server.start(&error));
    const std::uint16_t port = server.port();

    std::string connectError;
    auto first = net::TcpSocket::connect("127.0.0.1", port, &connectError);
    assert(first.has_value());
    auto second = net::TcpSocket::connect("127.0.0.1", port, &connectError);
    assert(second.has_value());

    // 超过连接上限的连接应被立即关闭。
    assert(closesWithin(*second, 2s));
    // 未完成 hello 的连接应在握手期限后被关闭。
    assert(closesWithin(*first, 3s));

    server.stop();
    return 0;
}
