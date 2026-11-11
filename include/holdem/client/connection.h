#ifndef HOLDEM_CLIENT_CONNECTION_H
#define HOLDEM_CLIENT_CONNECTION_H

#include "holdem/protocol/messages.h"

#include <functional>

namespace holdem::client {

using MessageFn = std::function<void(const protocol::Envelope&)>;
using CloseFn = std::function<void()>;

// 客户端连接抽象：RemoteSession 不直接依赖 TCP，便于用假连接做单测。
class IClientConnection {
public:
    virtual ~IClientConnection() = default;

    // 启动读循环；onMessage 在连接线程上调用，onClosed 在连接结束时调用一次。
    virtual void start(MessageFn onMessage, CloseFn onClosed) = 0;
    virtual bool send(const protocol::Envelope& envelope) = 0;
    virtual void close() = 0;
    virtual bool connected() const = 0;
};

} // namespace holdem::client

#endif
