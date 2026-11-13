#include "holdem/client/remote_session.h"
#include "holdem/net/frame.h"
#include "holdem/net/tcp.h"
#include "holdem/protocol/messages.h"
#include "holdem/server/server.h"

#include <cassert>
#include <chrono>
#include <memory>
#include <string>
#include <thread>

namespace {

using namespace holdem;
using namespace holdem::client;
using namespace holdem::server;
using namespace std::chrono_literals;

bool waitUntil(const std::function<bool()>& condition,
               std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (condition()) return true;
        std::this_thread::sleep_for(10ms);
    }
    return condition();
}

// 只发送、不读取的客户端：用于验证服务端写入队列不会阻塞其他玩家。
class SilentClient {
public:
    bool connect(std::uint16_t port) {
        std::string error;
        auto socket = net::TcpSocket::connect("127.0.0.1", port, &error);
        if (!socket.has_value()) return false;
        socket_ = std::move(*socket);
        return true;
    }

    bool send(const protocol::Envelope& envelope) {
        const std::string frame = net::encodeFrame(
            protocol::serializeEnvelope(envelope));
        return socket_.sendAll(frame);
    }

    template<typename T>
    bool send(const char* type, const T& payload, std::string id) {
        return send(protocol::makeMessage(type, payload, std::move(id)));
    }

private:
    net::TcpSocket socket_;
};

} // namespace

int main() {
    ServerOptions options;
    options.bindAddress = "127.0.0.1";
    options.port = 0;
    options.lobby.roomOptions.actionTimeout = 5s;
    options.lobby.roomOptions.nextHandDelay = 60s;
    options.lobby.roomOptions.botActionDelay = 0ms;

    Server server(std::move(options));
    std::string error;
    assert(server.start(&error));
    const std::uint16_t port = server.port();

    RemoteSession alice;
    assert(alice.connect("127.0.0.1", port, &error));
    assert(alice.sendHello("Alice"));
    assert(waitUntil([&] {
        return alice.snapshot().phase == SessionPhase::Lobby;
    }, 5s));

    protocol::RoomConfig config;
    config.mode = GameMode::Standard;
    config.maxSeats = 6;
    config.startingChips = 200;
    config.fillWithBots = true;
    assert(alice.createRoom(config));
    assert(waitUntil([&] {
        return alice.snapshot().room.has_value();
    }, 5s));
    const std::string roomCode = alice.snapshot().roomCode;
    assert(!roomCode.empty());

    SilentClient bob;
    assert(bob.connect(port));
    assert(bob.send(protocol::message_type::hello,
                    protocol::Hello{"slow", "Bob"}, "h-bob"));
    std::this_thread::sleep_for(50ms);
    assert(bob.send(protocol::message_type::joinRoom,
                    protocol::JoinRoom{roomCode}, "join-bob"));
    assert(bob.send(protocol::message_type::sit,
                    protocol::Sit{1}, "sit-bob"));
    assert(bob.send(protocol::message_type::ready,
                    protocol::Ready{true}, "ready-bob"));

    assert(alice.sit(0));
    assert(alice.setReady(true));
    assert(waitUntil([&] {
        const RemoteView view = alice.snapshot();
        if (!view.room.has_value() || view.room->seats.size() != 2) {
            return false;
        }
        for (const protocol::RoomSeat& seat : view.room->seats) {
            if (!seat.ready || !seat.connected) return false;
        }
        return true;
    }, 5s));

    assert(alice.startGame());
    std::uint64_t lastTurn = 0;
    assert(waitUntil([&] {
        const RemoteView view = alice.snapshot();
        if (!view.table.has_value()) return false;
        if (view.table->table.awaitingHumanAction) {
            const std::uint64_t turn =
                (view.table->meta.handId << 32) ^ view.table->meta.turnSeq;
            if (turn != lastTurn) {
                lastTurn = turn;
                alice.submitHumanAction(ActionCommand{CALL, 0});
            }
        }
        return view.table->table.roundEnded && view.handResult.has_value();
    }, 15s));

    const RemoteView result = alice.snapshot();
    assert(result.table.has_value());
    assert(result.table->table.roundEnded);
    assert(result.handResult.has_value());

    alice.close();
    server.stop();
    return 0;
}
