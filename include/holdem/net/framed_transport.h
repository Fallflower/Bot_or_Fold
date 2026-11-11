#ifndef HOLDEM_NET_FRAMED_TRANSPORT_H
#define HOLDEM_NET_FRAMED_TRANSPORT_H

#include "holdem/net/frame.h"
#include "holdem/net/transport.h"

#include <cstddef>
#include <deque>
#include <optional>
#include <string>
#include <string_view>

namespace holdem::net {

// 在字节流之上提供“一次一条完整 payload”的收发接口。
// receive() 非阻塞；半包会保留到下一次调用。
class FramedTransport {
public:
    explicit FramedTransport(ITransport& transport,
                             std::size_t maxFrameBytes = kMaxFrameBytes);

    bool send(std::string_view payload);
    std::optional<std::string> receive();

    void reset();

private:
    ITransport& transport_;
    std::size_t maxFrameBytes_;
    FrameDecoder decoder_;
    std::deque<std::string> ready_;
};

} // namespace holdem::net

#endif
