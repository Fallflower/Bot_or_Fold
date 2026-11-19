#include "holdem/server/connection.h"

#include "holdem/net/frame.h"

#include <array>
#include <chrono>
#include <exception>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace holdem::server {

namespace {
constexpr std::size_t kMaxOutboundQueue = 256;
constexpr int kMaxMessagesPerSecond = 100;
} // namespace

Connection::Connection(std::uint64_t id, net::TcpSocket socket,
                       MessageFn onMessage, CloseFn onClose)
    : id_(id),
      socket_(std::move(socket)),
      onMessage_(std::move(onMessage)),
      onClose_(std::move(onClose)) {}

Connection::~Connection() {
    stop();
}

bool Connection::start() {
    if (started_.exchange(true)) return true;
    activeThreads_ = 2;
    auto self = shared_from_this();

    try {
        std::thread([self] { self->readLoop(); }).detach();
    } catch (...) {
        // 读线程没有启动，此时没有线程会调用 finishThread()。
        activeThreads_ = 0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            running_ = false;
        }
        socket_.shutdown();
        publishClosed();
        return false;
    }

    try {
        std::thread([self] { self->writeLoop(); }).detach();
    } catch (...) {
        // 写线程没有启动：从计数中移除它。读线程退出时会完成最后一次
        // finishThread()；若读线程恰好已经结束，则在这里发布关闭完成。
        stop();
        if (activeThreads_.fetch_sub(1) == 1) {
            publishClosed();
        }
        return false;
    }
    return true;
}

void Connection::publishClosed() {
    std::call_once(closeOnce_, [this] {
        try {
            if (onClose_) onClose_();
        } catch (...) {
            // 关闭回调属于服务端清理路径，异常不能阻止完成通知。
        }
    });
    {
        std::lock_guard<std::mutex> lock(doneMutex_);
        closedComplete_ = true;
    }
    doneCv_.notify_all();
}

void Connection::finishThread() {
    if (activeThreads_.fetch_sub(1) == 1) {
        // 读/写线程都退出后再通知断开，确保 Server::stop() 的
        // waitClosed() 返回时不会再有线程回调已销毁的 Lobby。
        publishClosed();
    }
}

void Connection::waitClosed() {
    std::unique_lock<std::mutex> lock(doneMutex_);
    if (!started_.load()) {
        closedComplete_ = true;
        return;
    }
    doneCv_.wait(lock, [this] { return closedComplete_; });
}

void Connection::markFailed() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        running_ = false;
    }
    socket_.shutdown();
    cv_.notify_all();
}

void Connection::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        running_ = false;
    }
    socket_.shutdown();
    cv_.notify_all();
}

void Connection::send(const protocol::Envelope& envelope) {
    if (!running_) return;

    std::string frame;
    try {
        frame = net::encodeFrame(protocol::serializeEnvelope(envelope));
    } catch (const std::exception&) {
        markFailed();
        return;
    }

    bool overflow = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_) return;
        if (outbound_.size() >= kMaxOutboundQueue) {
            overflow = true;
        } else {
            outbound_.push_back(std::move(frame));
        }
    }
    if (overflow) {
        markFailed();
        return;
    }
    cv_.notify_one();
}

void Connection::sendProtocolError(protocol::ErrorCode code,
                                   const std::string& message) {
    protocol::ErrorResponse error;
    error.code = code;
    error.message = message;
    send(protocol::makeMessage(protocol::message_type::error, error));
}

void Connection::readLoop() {
    std::array<char, 8192> buffer{};
    net::FrameDecoder decoder;
    auto windowStart = std::chrono::steady_clock::now();
    int windowCount = 0;

    while (running_) {
        const std::ptrdiff_t received =
            socket_.receiveSome(buffer.data(), buffer.size());
        if (received == -2) continue;  // EINTR
        if (received <= 0) break;

        std::vector<std::string> payloads;
        try {
            decoder.feed(
                std::string_view(buffer.data(),
                                 static_cast<std::size_t>(received)),
                payloads);
        } catch (const net::FrameError& error) {
            sendProtocolError(protocol::ErrorCode::BadRequest,
                              std::string("framing error: ") + error.what());
            break;
        }

        bool rateLimited = false;
        for (std::string& payload : payloads) {
            if (!running_) break;

            const auto now = std::chrono::steady_clock::now();
            if (now - windowStart >= std::chrono::seconds(1)) {
                windowStart = now;
                windowCount = 0;
            }
            if (++windowCount > kMaxMessagesPerSecond) {
                sendProtocolError(protocol::ErrorCode::RateLimited,
                                  "too many messages");
                rateLimited = true;
                break;
            }

            try {
                const protocol::Envelope envelope =
                    protocol::parseEnvelope(payload);
                if (onMessage_) onMessage_(envelope);
            } catch (const protocol::ProtocolError& error) {
                sendProtocolError(error.code(), error.what());
            } catch (const std::exception& error) {
                sendProtocolError(protocol::ErrorCode::Internal,
                                  error.what());
            }
        }
        if (rateLimited) break;
    }

    stop();
    finishThread();
}

void Connection::writeLoop() {
    for (;;) {
        std::string frame;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this] {
                return !running_ || !outbound_.empty();
            });
            if (!running_) break;
            frame = std::move(outbound_.front());
            outbound_.pop_front();
        }

        if (!socket_.sendAll(frame)) {
            stop();
            break;
        }
    }
    finishThread();
}

} // namespace holdem::server
