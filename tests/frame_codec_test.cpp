#include "holdem/net/frame.h"

#include <cassert>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace holdem::net;

template<typename F>
void expectFrameError(FrameError::Reason expected, F&& fn,
                      const char* what) {
    bool caught = false;
    try {
        fn();
    } catch (const FrameError& error) {
        caught = true;
        assert(error.reason() == expected);
    }
    if (!caught) {
        throw std::runtime_error(std::string("expected FrameError: ") + what);
    }
}

std::string headerFor(std::uint32_t length) {
    std::string header(4, '\0');
    header[0] = static_cast<char>((length >> 24) & 0xFFU);
    header[1] = static_cast<char>((length >> 16) & 0xFFU);
    header[2] = static_cast<char>((length >> 8) & 0xFFU);
    header[3] = static_cast<char>(length & 0xFFU);
    return header;
}

} // namespace

int main() {
    // Big-endian 4-byte length prefix.
    {
        const std::string frame = encodeFrame("abc");
        assert(frame.size() == 7);
        assert(static_cast<std::uint8_t>(frame[0]) == 0);
        assert(static_cast<std::uint8_t>(frame[1]) == 0);
        assert(static_cast<std::uint8_t>(frame[2]) == 0);
        assert(static_cast<std::uint8_t>(frame[3]) == 3);
        assert(frame.substr(4) == "abc");
    }
    {
        const std::string payload(258, 'x');
        const std::string frame = encodeFrame(payload);
        assert(static_cast<std::uint8_t>(frame[0]) == 0);
        assert(static_cast<std::uint8_t>(frame[1]) == 0);
        assert(static_cast<std::uint8_t>(frame[2]) == 1);
        assert(static_cast<std::uint8_t>(frame[3]) == 2);
        assert(decodeSingleFrame(frame) == payload);
    }

    // Single frame and multiple frames in one feed.
    {
        assert(decodeSingleFrame(encodeFrame("one")) == "one");
        FrameDecoder decoder;
        const auto frames = decoder.feed(
            encodeFrame("one") + encodeFrame("two") + encodeFrame("three"));
        assert(frames.size() == 3);
        assert(frames[0] == "one");
        assert(frames[1] == "two");
        assert(frames[2] == "three");
        assert(decoder.bufferedBytes() == 0);
    }

    // Byte-by-byte delivery (fragmented header and payload).
    {
        const std::string frame = encodeFrame("fragmented");
        FrameDecoder decoder;
        std::size_t delivered = 0;
        std::vector<std::string> received;
        for (std::size_t i = 0; i < frame.size(); ++i) {
            received = decoder.feed(
                std::string_view(frame).substr(i, 1));
            delivered += received.size();
            if (i + 1 < frame.size()) {
                assert(received.empty());
            }
        }
        assert(delivered == 1);
        assert(received.size() == 1);
        assert(received[0] == "fragmented");
        assert(decoder.bufferedBytes() == 0);
    }

    // Partial header waits for more bytes.
    {
        const std::string frame = headerFor(3) + "abc";
        FrameDecoder decoder;
        assert(decoder.feed(std::string_view(frame).substr(0, 2)).empty());
        assert(decoder.bufferedBytes() == 2);
        assert(decoder.feed(std::string_view(frame).substr(2, 1)).empty());
        const auto frames =
            decoder.feed(std::string_view(frame).substr(3));
        assert(frames.size() == 1);
        assert(frames[0] == "abc");
        assert(decoder.bufferedBytes() == 0);
    }

    // Partial payload waits, then completes.
    {
        const std::string frame = encodeFrame("hello");
        FrameDecoder decoder;
        assert(decoder.feed(
                   std::string_view(frame).substr(0, 6)).empty());
        const auto frames = decoder.feed(
            std::string_view(frame).substr(6));
        assert(frames.size() == 1);
        assert(frames[0] == "hello");
    }

    // One complete frame + partial next frame in a single feed.
    {
        const std::string first = encodeFrame("first");
        const std::string second = encodeFrame("second");
        FrameDecoder decoder;
        const auto frames = decoder.feed(
            first + std::string(std::string_view(second).substr(0, 3)));
        assert(frames.size() == 1);
        assert(frames[0] == "first");
        assert(decoder.bufferedBytes() == 3);
        const auto rest = decoder.feed(
            std::string_view(second).substr(3));
        assert(rest.size() == 1);
        assert(rest[0] == "second");
    }

    // Empty input is a no-op.
    {
        FrameDecoder decoder;
        assert(decoder.feed(std::string_view()).empty());
        assert(decoder.bufferedBytes() == 0);
    }

    // Maximum frame size is accepted.
    {
        const std::string payload(kMaxFrameBytes, 'm');
        FrameDecoder decoder;
        const auto frames = decoder.feed(encodeFrame(payload));
        assert(frames.size() == 1);
        assert(frames[0].size() == kMaxFrameBytes);
        assert(frames[0] == payload);
    }

    // Custom decoder limits are enforced.
    {
        FrameDecoder small(4);
        const auto frames = small.feed(encodeFrame("abcd"));
        assert(frames.size() == 1);
        assert(frames[0] == "abcd");
    }
    {
        FrameDecoder small(4);
        expectFrameError(FrameError::Reason::TooLarge,
                         [&] { (void)small.feed(encodeFrame("abcde")); },
                         "custom smaller decoder limit");
    }

    // Oversized/empty frames are rejected and poison the decoder.
    expectFrameError(FrameError::Reason::TooLarge,
                     [] { (void)encodeFrame(std::string(kMaxFrameBytes + 1, 'x')); },
                     "encode oversized payload");
    expectFrameError(FrameError::Reason::ZeroLength,
                     [] { (void)encodeFrame(std::string_view()); },
                     "encode empty payload");
    {
        FrameDecoder decoder;
        const std::string oversizedHeader = headerFor(kMaxFrameBytes + 1);
        expectFrameError(
            FrameError::Reason::TooLarge,
            [&] { (void)decoder.feed(oversizedHeader); },
            "decode oversized length");
        assert(decoder.failed());
        expectFrameError(FrameError::Reason::Malformed,
                         [&] { (void)decoder.feed(encodeFrame("ok")); },
                         "feed after failure");
        decoder.reset();
        assert(!decoder.failed());
        const auto frames = decoder.feed(encodeFrame("ok"));
        assert(frames.size() == 1);
        assert(frames[0] == "ok");
    }
    {
        FrameDecoder decoder;
        expectFrameError(FrameError::Reason::ZeroLength,
                         [&] { (void)decoder.feed(headerFor(0)); },
                         "decode zero length");
        assert(decoder.failed());
    }

    // decodeSingleFrame rejects incomplete input, trailing bytes and
    // multiple frames.
    expectFrameError(FrameError::Reason::Malformed,
                     [] { (void)decodeSingleFrame(""); },
                     "empty input");
    expectFrameError(
        FrameError::Reason::Malformed,
        [] { (void)decodeSingleFrame(headerFor(5) + "abc"); },
        "incomplete payload");
    expectFrameError(
        FrameError::Reason::Malformed,
        [] { (void)decodeSingleFrame(encodeFrame("abc") + "x"); },
        "trailing bytes");
    expectFrameError(
        FrameError::Reason::Malformed,
        [] {
            (void)decodeSingleFrame(
                encodeFrame("a") + encodeFrame("b"));
        },
        "two frames");

    // Deterministic fuzz smoke: 10k random byte sequences must either decode
    // or raise FrameError; any other exception is a failure.
    {
        std::mt19937 rng(0x5EEDF00D);
        std::uniform_int_distribution<int> sizeDist(0, 160);
        std::uniform_int_distribution<int> byteDist(0, 255);
        int frameCount = 0;
        int errorCount = 0;
        for (int iteration = 0; iteration < 10000; ++iteration) {
            FrameDecoder decoder;
            std::string chunk;
            chunk.resize(static_cast<std::size_t>(sizeDist(rng)));
            for (char& byte : chunk) {
                byte = static_cast<char>(byteDist(rng));
            }
            try {
                const auto frames = decoder.feed(chunk);
                frameCount += static_cast<int>(frames.size());
            } catch (const FrameError&) {
                ++errorCount;
            }
        }
        assert(frameCount + errorCount > 0);
    }

    return 0;
}
