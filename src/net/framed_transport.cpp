#include "holdem/net/framed_transport.h"

#include <vector>

namespace holdem::net {

FramedTransport::FramedTransport(ITransport& transport,
                                 std::size_t maxFrameBytes)
    : transport_(transport),
      maxFrameBytes_(maxFrameBytes),
      decoder_(maxFrameBytes) {}

bool FramedTransport::send(std::string_view payload) {
    if (payload.size() > maxFrameBytes_) {
        throw FrameError(FrameError::Reason::TooLarge,
                         "frame payload exceeds the configured limit");
    }
    return transport_.send(encodeFrame(payload));
}

std::optional<std::string> FramedTransport::receive() {
    if (!ready_.empty()) {
        std::string payload = std::move(ready_.front());
        ready_.pop_front();
        return payload;
    }

    const std::optional<std::string> bytes = transport_.receive();
    if (!bytes.has_value()) {
        return std::nullopt;
    }

    std::vector<std::string> decoded;
    decoder_.feed(*bytes, decoded);
    for (std::string& payload : decoded) {
        ready_.push_back(std::move(payload));
    }

    if (ready_.empty()) {
        return std::nullopt;
    }
    std::string payload = std::move(ready_.front());
    ready_.pop_front();
    return payload;
}

void FramedTransport::reset() {
    decoder_.reset();
    ready_.clear();
}

} // namespace holdem::net
