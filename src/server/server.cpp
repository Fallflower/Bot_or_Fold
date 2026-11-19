#include "holdem/server/server.h"

#include "holdem/net/tcp.h"
#include "holdem/server/connection.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace holdem::server {

namespace {

std::size_t residentBytes() {
#if defined(__linux__)
    std::ifstream status("/proc/self/status");
    std::string line;
    while (std::getline(status, line)) {
        if (line.rfind("VmRSS:", 0) != 0) continue;
        std::size_t value = 0;
        for (std::size_t i = 6; i < line.size(); ++i) {
            const unsigned char ch = static_cast<unsigned char>(line[i]);
            if (ch >= '0' && ch <= '9') {
                value = value * 10 + static_cast<std::size_t>(ch - '0');
            } else if (value > 0) {
                break;
            }
        }
        return value * 1024;
    }
#endif
    return 0;
}

} // namespace

struct Server::Impl {
    explicit Impl(ServerOptions opts)
        : options(std::move(opts)),
          lobby(options.lobby,
                [this](std::uint64_t connectionId,
                       const protocol::Envelope& envelope) {
                    sendToConnection(connectionId, envelope);
                }) {}

    void sendToConnection(std::uint64_t connectionId,
                          const protocol::Envelope& envelope) {
        std::shared_ptr<Connection> connection;
        {
            std::lock_guard<std::mutex> lock(connectionsMutex);
            const auto it = connections.find(connectionId);
            if (it == connections.end()) return;
            connection = it->second;
        }
        connection->send(envelope);
    }

    void onConnectionClosed(std::uint64_t connectionId) {
        lobby.disconnect(connectionId);
        std::lock_guard<std::mutex> lock(connectionsMutex);
        connections.erase(connectionId);
        connectionCreated.erase(connectionId);
    }

    void acceptLoop() {
        while (running) {
            std::string error;
            std::optional<net::TcpSocket> socket;
            if (listener.has_value()) {
                socket = listener->accept(&error);
            }
            if (!socket.has_value()) {
                if (!running) break;
                std::unique_lock<std::mutex> lock(stopMutex);
                stopCv.wait_for(lock, std::chrono::milliseconds(10),
                                [this] { return !running.load(); });
                continue;
            }
            if (!running) break;  // 关闭期间刚接受的连接直接丢弃

            {
                std::lock_guard<std::mutex> lock(connectionsMutex);
                if (options.maxConnections > 0
                    && connections.size() >= options.maxConnections) {
                    socket->close();
                    continue;
                }
            }

            const std::uint64_t id = nextConnectionId++;
            auto connection = std::make_shared<Connection>(
                id, std::move(*socket),
                [this, id](const protocol::Envelope& envelope) {
                    lobby.handle(id, envelope);
                },
                [this, id] { onConnectionClosed(id); });
            {
                std::lock_guard<std::mutex> lock(connectionsMutex);
                connections.emplace(id, connection);
                connectionCreated.emplace(id, Clock::now());
            }
            // 线程创建失败时 start() 已完成关闭通知并返回 false；
            // 绝不让异常逃出 accept 线程。
            (void)connection->start();
        }
    }

    void tickLoop() {
        while (running) {
            const Clock::time_point now = Clock::now();
            lobby.tick(now);

            if (options.handshakeTimeout.count() > 0) {
                std::vector<std::pair<std::uint64_t,
                                      std::shared_ptr<Connection>>> pending;
                {
                    std::lock_guard<std::mutex> lock(connectionsMutex);
                    for (const auto& entry : connectionCreated) {
                        if (now - entry.second >= options.handshakeTimeout) {
                            const auto connection = connections.find(entry.first);
                            if (connection != connections.end()) {
                                pending.emplace_back(entry.first,
                                                     connection->second);
                            }
                        }
                    }
                }
                for (const auto& entry : pending) {
                    if (!lobby.authenticated(entry.first)) {
                        entry.second->stop();
                    }
                }
            }

            std::unique_lock<std::mutex> lock(stopMutex);
            stopCv.wait_for(lock, std::chrono::milliseconds(20),
                            [this] { return !running.load(); });
        }
    }

    ServerOptions options;
    Lobby lobby;
    std::optional<net::TcpListener> listener;
    std::atomic<bool> running{false};
    std::thread acceptThread;
    std::thread tickThread;
    std::mutex connectionsMutex;
    std::unordered_map<std::uint64_t, std::shared_ptr<Connection>>
        connections;
    std::unordered_map<std::uint64_t, Clock::time_point> connectionCreated;
    std::atomic<std::uint64_t> nextConnectionId{1};
    std::mutex stopMutex;
    std::condition_variable stopCv;
};

Server::Server(ServerOptions options)
    : impl_(std::make_unique<Impl>(std::move(options))) {}

Server::~Server() {
    stop();
}

bool Server::start(std::string* error) {
    if (impl_->running.exchange(true)) {
        return true;
    }

    std::string bindError;
    auto listener = net::TcpListener::bindAndListen(
        impl_->options.bindAddress, impl_->options.port, &bindError);
    if (!listener.has_value()) {
        impl_->running = false;
        if (error != nullptr) *error = bindError;
        return false;
    }
    impl_->listener.emplace(std::move(*listener));
    impl_->acceptThread = std::thread([this] { impl_->acceptLoop(); });
    impl_->tickThread = std::thread([this] { impl_->tickLoop(); });
    return true;
}

void Server::stop() {
    if (!impl_) return;
    impl_->running = false;
    impl_->stopCv.notify_all();

    // 先等 accept 线程退出，再关闭监听 socket，避免跨线程关闭的竞态。
    // TcpListener::accept 使用 200ms select 超时，因此最长等待约 200ms。
    if (impl_->acceptThread.joinable()) {
        impl_->acceptThread.join();
    }
    if (impl_->listener.has_value()) {
        impl_->listener->close();
    }

    std::vector<std::shared_ptr<Connection>> connections;
    {
        std::lock_guard<std::mutex> lock(impl_->connectionsMutex);
        connections.reserve(impl_->connections.size());
        for (const auto& entry : impl_->connections) {
            connections.push_back(entry.second);
        }
    }
    for (const auto& connection : connections) {
        connection->stop();
    }
    for (const auto& connection : connections) {
        connection->waitClosed();
    }

    if (impl_->tickThread.joinable()) {
        impl_->tickThread.join();
    }

    {
        std::lock_guard<std::mutex> lock(impl_->connectionsMutex);
        impl_->connections.clear();
        impl_->connectionCreated.clear();
    }
    impl_->listener.reset();
}

std::uint16_t Server::port() const {
    return impl_->listener.has_value() ? impl_->listener->port() : 0;
}

ServerStats Server::stats() const {
    ServerStats result;
    {
        std::lock_guard<std::mutex> lock(impl_->connectionsMutex);
        result.connections = impl_->connections.size();
    }
    result.sessions = impl_->lobby.sessionCount();
    result.rooms = impl_->lobby.roomCount();
    result.residentBytes = residentBytes();
    return result;
}

Lobby& Server::lobby() {
    return impl_->lobby;
}

const Lobby& Server::lobby() const {
    return impl_->lobby;
}

} // namespace holdem::server
