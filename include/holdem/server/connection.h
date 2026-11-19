#ifndef HOLDEM_SERVER_CONNECTION_H
#define HOLDEM_SERVER_CONNECTION_H

#include "holdem/net/tcp.h"
#include "holdem/protocol/messages.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>

namespace holdem::server {

// 单客户端连接：读线程解析帧与消息，写线程从有界队列发送。
// 对象由 shared_ptr 保活，两个线程退出后才会销毁。
class Connection : public std::enable_shared_from_this<Connection> {
public:
    using MessageFn = std::function<void(const protocol::Envelope&)>;
    using CloseFn = std::function<void()>;

    Connection(std::uint64_t id, net::TcpSocket socket,
               MessageFn onMessage, CloseFn onClose);
    ~Connection();

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    // 启动读写线程；线程创建失败时返回 false 并已完成关闭通知。
    bool start();
    void send(const protocol::Envelope& envelope);
    void stop();
    // 等待读/写线程完全退出；用于服务器优雅关闭。
    void waitClosed();

    std::uint64_t id() const { return id_; }

private:
    void readLoop();
    void writeLoop();
    void finishThread();
    void publishClosed();
    void markFailed();
    void sendProtocolError(protocol::ErrorCode code,
                           const std::string& message);

    std::uint64_t id_ = 0;
    net::TcpSocket socket_;
    MessageFn onMessage_;
    CloseFn onClose_;

    std::atomic<bool> running_{true};
    std::atomic<bool> started_{false};
    std::atomic<int> activeThreads_{0};
    std::once_flag closeOnce_;

    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::string> outbound_;

    std::mutex doneMutex_;
    std::condition_variable doneCv_;
    bool closedComplete_ = false;
};

} // namespace holdem::server

#endif
