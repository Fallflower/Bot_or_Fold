#include "holdem/net/frame.h"
#include "holdem/net/framed_transport.h"
#include "holdem/net/transport.h"

#include <cassert>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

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
    // Basic byte transport.
    {
        auto pair = MemoryTransport::createPair();
        MemoryTransport& a = *pair.first;
        MemoryTransport& b = *pair.second;
        assert(!a.closed());
        assert(!b.closed());
        assert(a.pending() == 0);
        assert(b.pending() == 0);

        assert(a.send("hello"));
        assert(a.pending() == 0);
        assert(b.pending() == 1);
        const std::optional<std::string> received = b.receive();
        assert(received.has_value());
        assert(*received == "hello");
        assert(!b.receive().has_value());

        assert(b.send("world"));
        const std::optional<std::string> back = a.receive();
        assert(back.has_value());
        assert(*back == "world");
        assert(!a.receive().has_value());
    }

    // Empty sends are no-ops, and two pairs are isolated.
    {
        auto pair = MemoryTransport::createPair();
        MemoryTransport& a = *pair.first;
        MemoryTransport& b = *pair.second;
        assert(a.send(std::string_view()));
        assert(b.pending() == 0);

        auto other = MemoryTransport::createPair();
        assert(a.send("only-this-pair"));
        assert(other.second->receive() == std::nullopt);
        assert(b.receive().has_value());
    }

    // Closing an endpoint stops both directions and clears its own inbox.
    {
        auto pair = MemoryTransport::createPair();
        MemoryTransport& a = *pair.first;
        MemoryTransport& b = *pair.second;

        assert(a.send("queued"));
        b.close();
        assert(b.closed());
        assert(!b.send("no"));
        assert(!a.send("no"));
        assert(!b.receive().has_value());
        assert(a.receive() == std::nullopt);  // a has nothing queued
        assert(b.pending() == 0);
    }
    {
        auto pair = MemoryTransport::createPair();
        MemoryTransport& a = *pair.first;
        MemoryTransport& b = *pair.second;
        assert(a.send("in-flight"));
        a.close();
        assert(a.closed());
        const auto received = b.receive();
        assert(received.has_value());
        assert(*received == "in-flight");
        assert(!b.send("reply"));  // peer closed
    }

    // Framed transport: one message each direction.
    {
        auto pair = MemoryTransport::createPair();
        FramedTransport client(*pair.first);
        FramedTransport server(*pair.second);

        assert(client.send("ping-payload"));
        const auto received = server.receive();
        assert(received.has_value());
        assert(*received == "ping-payload");
        assert(!server.receive().has_value());

        assert(server.send("pong-payload"));
        const auto reply = client.receive();
        assert(reply.has_value());
        assert(*reply == "pong-payload");
    }

    // Partial frame delivery across multiple receive() calls.
    {
        auto pair = MemoryTransport::createPair();
        MemoryTransport& sender = *pair.first;
        FramedTransport receiver(*pair.second);

        const std::string frame = encodeFrame("split-frame");
        assert(sender.send(std::string_view(frame).substr(0, 5)));
        assert(!receiver.receive().has_value());
        assert(sender.send(std::string_view(frame).substr(5)));

        const auto received = receiver.receive();
        assert(received.has_value());
        assert(*received == "split-frame");
    }

    // Multiple frames arriving in one chunk are queued in order.
    {
        auto pair = MemoryTransport::createPair();
        MemoryTransport& sender = *pair.first;
        FramedTransport receiver(*pair.second);

        assert(sender.send(encodeFrame("first") + encodeFrame("second")));
        const auto first = receiver.receive();
        const auto second = receiver.receive();
        assert(first.has_value());
        assert(second.has_value());
        assert(*first == "first");
        assert(*second == "second");
        assert(!receiver.receive().has_value());
    }

    // Oversized/zero-length frames raise FrameError at the framed layer.
    {
        auto pair = MemoryTransport::createPair();
        MemoryTransport& sender = *pair.first;
        FramedTransport receiver(*pair.second);

        assert(sender.send(headerFor(kMaxFrameBytes + 1)));
        expectFrameError(FrameError::Reason::TooLarge,
                         [&] { (void)receiver.receive(); },
                         "oversized frame");
    }
    {
        auto pair = MemoryTransport::createPair();
        MemoryTransport& sender = *pair.first;
        FramedTransport receiver(*pair.second);

        assert(sender.send(headerFor(0)));
        expectFrameError(FrameError::Reason::ZeroLength,
                         [&] { (void)receiver.receive(); },
                         "zero-length frame");
    }
    {
        auto pair = MemoryTransport::createPair();
        FramedTransport sender(*pair.first);
        expectFrameError(FrameError::Reason::ZeroLength,
                         [&] { (void)sender.send(std::string_view()); },
                         "send empty payload");
    }

    // Custom frame limits apply to both send and receive.
    {
        auto pair = MemoryTransport::createPair();
        FramedTransport sender(*pair.first, 4);
        FramedTransport receiver(*pair.second, 4);

        assert(sender.send("abcd"));
        const auto received = receiver.receive();
        assert(received.has_value());
        assert(*received == "abcd");
        expectFrameError(FrameError::Reason::TooLarge,
                         [&] { (void)sender.send("abcde"); },
                         "custom outbound limit");
    }
    {
        auto pair = MemoryTransport::createPair();
        MemoryTransport& sender = *pair.first;
        FramedTransport receiver(*pair.second, 4);
        assert(sender.send(encodeFrame("abcde")));
        expectFrameError(FrameError::Reason::TooLarge,
                         [&] { (void)receiver.receive(); },
                         "custom inbound limit");
    }

    // Concurrent bidirectional sends must not lose or corrupt data.
    {
        auto pair = MemoryTransport::createPair();
        MemoryTransport& a = *pair.first;
        MemoryTransport& b = *pair.second;

        constexpr int kMessagesPerSide = 2000;
        std::thread senderA([&a] {
            for (int i = 0; i < kMessagesPerSide; ++i) {
                assert(a.send("A" + std::to_string(i)));
            }
        });
        std::thread senderB([&b] {
            for (int i = 0; i < kMessagesPerSide; ++i) {
                assert(b.send("B" + std::to_string(i)));
            }
        });

        int receivedA = 0;
        int receivedB = 0;
        long long sumA = 0;
        long long sumB = 0;
        while (receivedA < kMessagesPerSide || receivedB < kMessagesPerSide) {
            if (const auto message = a.receive()) {
                assert(message->size() > 1);
                assert((*message)[0] == 'B');
                sumB += std::stoll(message->substr(1));
                ++receivedB;
            }
            if (const auto message = b.receive()) {
                assert(message->size() > 1);
                assert((*message)[0] == 'A');
                sumA += std::stoll(message->substr(1));
                ++receivedA;
            }
            if (receivedA < kMessagesPerSide || receivedB < kMessagesPerSide) {
                std::this_thread::yield();
            }
        }
        senderA.join();
        senderB.join();

        const long long expected =
            static_cast<long long>(kMessagesPerSide)
            * (kMessagesPerSide - 1) / 2;
        assert(receivedA == kMessagesPerSide);
        assert(receivedB == kMessagesPerSide);
        assert(sumA == expected);
        assert(sumB == expected);
    }

    // reset() clears a decoder failure so the framed transport can be reused.
    {
        auto pair = MemoryTransport::createPair();
        MemoryTransport& sender = *pair.first;
        FramedTransport receiver(*pair.second);

        assert(sender.send(headerFor(kMaxFrameBytes + 1)));
        expectFrameError(FrameError::Reason::TooLarge,
                         [&] { (void)receiver.receive(); },
                         "oversized before reset");
        receiver.reset();
        assert(sender.send(encodeFrame("after-reset")));
        const auto received = receiver.receive();
        assert(received.has_value());
        assert(*received == "after-reset");
    }

    return 0;
}
