#include "holdem/net/frame.h"

#include <cstring>

namespace holdem::net {

std::string encodeFrame(std::string_view payload) {
    if (payload.empty()) {
        throw FrameError(FrameError::Reason::ZeroLength,
                         "cannot encode an empty frame");
    }
    if (payload.size() > kMaxFrameBytes) {
        throw FrameError(FrameError::Reason::TooLarge,
                         "frame payload exceeds the 64 KiB limit");
    }

    const std::uint32_t length = static_cast<std::uint32_t>(payload.size());
    std::string frame;
    frame.resize(4 + payload.size());
    frame[0] = static_cast<char>((length >> 24) & 0xFFU);
    frame[1] = static_cast<char>((length >> 16) & 0xFFU);
    frame[2] = static_cast<char>((length >> 8) & 0xFFU);
    frame[3] = static_cast<char>(length & 0xFFU);
    if (!payload.empty()) {
        std::memcpy(frame.data() + 4, payload.data(), payload.size());
    }
    return frame;
}

FrameDecoder::FrameDecoder(std::size_t maxFrameBytes)
    : maxFrameBytes_(maxFrameBytes) {}

void FrameDecoder::feed(std::string_view bytes,
                        std::vector<std::string>& out) {
    if (failed_) {
        throw FrameError(FrameError::Reason::Malformed,
                         "frame decoder is in a failed state");
    }

    buffer_.insert(buffer_.end(), bytes.begin(), bytes.end());

    const std::size_t size = buffer_.size();
    while (size - readOffset_ >= 4) {
        const std::uint8_t* header = buffer_.data() + readOffset_;
        const std::uint32_t length =
            (static_cast<std::uint32_t>(header[0]) << 24)
            | (static_cast<std::uint32_t>(header[1]) << 16)
            | (static_cast<std::uint32_t>(header[2]) << 8)
            | static_cast<std::uint32_t>(header[3]);

        if (length == 0) {
            failed_ = true;
            buffer_.clear();
            readOffset_ = 0;
            throw FrameError(FrameError::Reason::ZeroLength,
                             "received a zero-length frame");
        }
        if (length > maxFrameBytes_) {
            failed_ = true;
            buffer_.clear();
            readOffset_ = 0;
            throw FrameError(FrameError::Reason::TooLarge,
                             "frame payload exceeds the configured limit");
        }
        if (size - readOffset_ < 4 + static_cast<std::size_t>(length)) {
            break;
        }

        out.emplace_back(
            reinterpret_cast<const char*>(buffer_.data() + readOffset_ + 4),
            static_cast<std::size_t>(length));
        readOffset_ += 4 + static_cast<std::size_t>(length);
    }

    if (readOffset_ == buffer_.size()) {
        buffer_.clear();
        readOffset_ = 0;
    } else if (readOffset_ > 0) {
        buffer_.erase(buffer_.begin(),
                      buffer_.begin() + static_cast<std::ptrdiff_t>(readOffset_));
        readOffset_ = 0;
    }
}

std::vector<std::string> FrameDecoder::feed(std::string_view bytes) {
    std::vector<std::string> out;
    feed(bytes, out);
    return out;
}

void FrameDecoder::reset() {
    buffer_.clear();
    readOffset_ = 0;
    failed_ = false;
}

std::string decodeSingleFrame(std::string_view frame) {
    FrameDecoder decoder;
    std::vector<std::string> frames = decoder.feed(frame);
    if (frames.size() != 1 || decoder.bufferedBytes() != 0) {
        throw FrameError(FrameError::Reason::Malformed,
                         "input does not contain exactly one complete frame");
    }
    return frames.front();
}

} // namespace holdem::net
