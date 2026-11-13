#include "holdem/client/remote_session.h"
#include "holdem/server/server.h"

#include <cassert>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace holdem;
using namespace holdem::client;
using namespace holdem::server;
using namespace std::chrono_literals;

struct RoomClients {
    std::string code;
    GameMode mode = GameMode::Standard;
    std::unique_ptr<RemoteSession> alice;
    std::unique_ptr<RemoteSession> bob;
    std::uint64_t lastTurnAlice = 0;
    std::uint64_t lastTurnBob = 0;
};

bool waitUntil(const std::function<bool()>& condition,
               std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (condition()) return true;
        std::this_thread::sleep_for(10ms);
    }
    return condition();
}

bool connectAndHello(RemoteSession& session, std::uint16_t port,
                     const std::string& name) {
    std::string error;
    if (!session.connect("127.0.0.1", port, &error)) return false;
    if (!session.sendHello(name)) return false;
    return waitUntil([&] {
        return session.snapshot().phase == SessionPhase::Lobby;
    }, 5s);
}

bool makeRoom(RoomClients& room, std::uint16_t port, int index) {
    room.mode = index % 2 == 0 ? GameMode::Standard : GameMode::ShortDeck;
    room.alice = std::make_unique<RemoteSession>();
    room.bob = std::make_unique<RemoteSession>();
    if (!connectAndHello(*room.alice, port,
                         "Alice" + std::to_string(index))) {
        return false;
    }
    if (!connectAndHello(*room.bob, port,
                         "Bob" + std::to_string(index))) {
        return false;
    }

    protocol::RoomConfig config;
    config.mode = room.mode;
    config.maxSeats = 6;
    config.startingChips = 200;
    config.fillWithBots = true;
    if (!room.alice->createRoom(config)) return false;
    if (!waitUntil([&] {
        return room.alice->snapshot().room.has_value()
            && room.alice->snapshot().phase == SessionPhase::InRoom;
    }, 5s)) {
        return false;
    }
    const auto created = room.alice->snapshot();
    room.code = created.roomCode;
    if (room.code.empty()) return false;

    if (!room.bob->joinRoom(room.code)) return false;
    if (!waitUntil([&] {
        return room.bob->snapshot().room.has_value()
            && room.bob->snapshot().room->roomCode == room.code;
    }, 5s)) {
        return false;
    }

    room.alice->sit(0);
    room.bob->sit(1);
    room.alice->setReady(true);
    room.bob->setReady(true);
    if (!waitUntil([&] {
        const auto a = room.alice->snapshot();
        const auto b = room.bob->snapshot();
        return a.room.has_value() && b.room.has_value()
            && a.room->seats.size() == 2 && b.room->seats.size() == 2
            && a.room->seats[0].ready && a.room->seats[1].ready;
    }, 5s)) {
        return false;
    }

    return room.alice->startGame();
}

void actIfNeeded(RemoteSession& session, std::uint64_t& lastTurn) {
    const RemoteView view = session.snapshot();
    if (!view.table.has_value() || view.table->table.roundEnded) return;
    if (!view.table->table.awaitingHumanAction) return;
    const std::uint64_t turn =
        (view.table->meta.handId << 32) ^ view.table->meta.turnSeq;
    if (turn == lastTurn) return;
    lastTurn = turn;
    session.submitHumanAction(ActionCommand{CALL, 0});
}

} // namespace

int main() {
    int roomCount = 6;
    if (const char* value = std::getenv("HOLDEM_SOAK_ROOMS")) {
        const int parsed = std::atoi(value);
        if (parsed >= 1 && parsed <= 50) roomCount = parsed;
    }

    ServerOptions options;
    options.bindAddress = "127.0.0.1";
    options.port = 0;
    options.lobby.maxRooms = static_cast<std::size_t>(roomCount);
    options.lobby.roomOptions.actionTimeout = 5s;
    options.lobby.roomOptions.nextHandDelay = 60s;
    options.lobby.roomOptions.botActionDelay = 0ms;
    options.lobby.roomOptions.seedBase = 0x5011;

    Server server(std::move(options));
    std::string error;
    assert(server.start(&error));
    const std::uint16_t port = server.port();

    std::vector<RoomClients> rooms(static_cast<std::size_t>(roomCount));
    for (int i = 0; i < roomCount; ++i) {
        assert(makeRoom(rooms[static_cast<std::size_t>(i)], port, i));
    }

    const ServerStats stats = server.stats();
    assert(stats.rooms >= static_cast<std::size_t>(roomCount));
    assert(stats.connections >= static_cast<std::size_t>(roomCount * 2));
    assert(stats.sessions >= static_cast<std::size_t>(roomCount * 2));

    const auto deadline = std::chrono::steady_clock::now() + 30s;
    while (std::chrono::steady_clock::now() < deadline) {
        bool allDone = true;
        for (RoomClients& room : rooms) {
            actIfNeeded(*room.alice, room.lastTurnAlice);
            actIfNeeded(*room.bob, room.lastTurnBob);
            const auto a = room.alice->snapshot();
            const auto b = room.bob->snapshot();
            if (!a.table.has_value() || !b.table.has_value()
                || !a.table->table.roundEnded
                || !b.table->table.roundEnded
                || !a.handResult.has_value()
                || !b.handResult.has_value()) {
                allDone = false;
            }
            if (a.table.has_value()) {
                assert(a.table->meta.roomCode == room.code);
                assert(a.table->table.players.size() == 6);
            }
            if (b.table.has_value()) {
                assert(b.table->meta.roomCode == room.code);
                assert(b.table->table.players.size() == 6);
                if (a.table.has_value()) {
                    assert(b.table->meta.handId == a.table->meta.handId);
                }
            }
            assert(room.alice->view().config.mode == room.mode);
            assert(room.bob->view().config.mode == room.mode);
        }
        if (allDone) break;
        std::this_thread::sleep_for(20ms);
    }

    for (RoomClients& room : rooms) {
        const auto a = room.alice->snapshot();
        const auto b = room.bob->snapshot();
        assert(a.table.has_value() && a.table->table.roundEnded);
        assert(b.table.has_value() && b.table->table.roundEnded);
        assert(a.handResult.has_value() && b.handResult.has_value());
        assert(a.handResult->handId == b.handResult->handId);
        assert(a.table->meta.roomCode == room.code);
        assert(b.table->meta.roomCode == room.code);
    }

    for (RoomClients& room : rooms) {
        room.alice->close();
        room.bob->close();
    }
    server.stop();
    return 0;
}
