#ifndef HOLDEM_NET_FRAME_H
#define HOLDEM_NET_FRAME_H

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace holdem::net {

// 与协议层保持一致：单帧最大 64 KiB。
inline constexpr std::size_t kMaxFrameBytes = 64 * 1024;

class FrameError final : public std::runtime_error {
public:
    enum class Reason {
        TooLarge,
        ZeroLength,
        Malformed
    };

    FrameError(Reason reason, const std::string& message)
        : std::runtime_error(message), reason_(reason) {}

    Reason reason() const noexcept { return reason_; }

private:
    Reason reason_;
};

// 输出 4 字节大端长度 + payload。
std::string encodeFrame(std::string_view payload);

// 增量解码器：可处理半包、粘包，并在越界时进入永久失败状态。
class FrameDecoder {
public:
    explicit FrameDecoder(std::size_t maxFrameBytes = kMaxFrameBytes);

    // 追加字节并把已完成的完整 payload 追加到 out。
    void feed(std::string_view bytes, std::vector<std::string>& out);
    std::vector<std::string> feed(std::string_view bytes);

    void reset();

    std::size_t bufferedBytes() const { return buffer_.size() - readOffset_; }
    bool failed() const { return failed_; }

private:
    std::size_t maxFrameBytes_;
    std::vector<std::uint8_t> buffer_;
    std::size_t readOffset_ = 0;
    bool failed_ = false;
};

// 仅用于测试/一次性解析：要求输入恰好包含一个完整帧，且没有多余字节。
std::string decodeSingleFrame(std::string_view frame);

} // namespace holdem::net

#endif
