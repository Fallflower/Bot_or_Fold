#include "holdem/client/remote_session.h"
#include "holdem/server/server.h"

#include <cassert>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>

namespace {

using namespace holdem;
using namespace holdem::client;
using namespace holdem::server;
using namespace std::chrono_literals;

template<typename Predicate>
bool waitUntil(Predicate&& predicate,
               std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (predicate()) return true;
        std::this_thread::sleep_for(5ms);
    }
    return false;
}

bool roomHasSeat(const RemoteView& view, std::uint64_t playerId,
                 bool connected, bool ready) {
    if (!view.room.has_value()) return false;
    for (const protocol::RoomSeat& seat : view.room->seats) {
        if (seat.playerId == playerId) {
            return seat.connected == connected && seat.ready == ready;
        }
    }
    return false;
}

} // namespace

int main() {
    ServerOptions options;
    options.bindAddress = "127.0.0.1";
    options.port = 0;
    options.lobby.roomOptions.actionTimeout = 30s;
    options.lobby.roomOptions.nextHandDelay = 30s;
    options.lobby.roomOptions.reconnectGrace = 30s;

    Server server(std::move(options));
    std::string startError;
    assert(server.start(&startError));
    const std::uint16_t port = server.port();
    assert(port != 0);

    RemoteSession alice;
    RemoteSession bob;
    std::string connectError;
    assert(alice.connect("127.0.0.1", port, &connectError));
    assert(bob.connect("127.0.0.1", port, &connectError));
    assert(alice.sendHello("Alice"));
    assert(bob.sendHello("Bob"));
    assert(waitUntil([&] {
               return alice.snapshot().phase == SessionPhase::Lobby
                   && bob.snapshot().phase == SessionPhase::Lobby;
           },
           5s));

    protocol::RoomConfig roomConfig;
    roomConfig.mode = GameMode::Standard;
    roomConfig.maxSeats = 2;
    roomConfig.startingChips = 200;
    roomConfig.fillWithBots = false;
    assert(alice.createRoom(roomConfig));
    assert(waitUntil(
        [&] {
            const RemoteView view = alice.snapshot();
            return view.room.has_value()
                && view.room->roomCode.size() == 6;
        },
        5s));
    const std::string roomCode = alice.snapshot().roomCode;
    assert(roomCode.size() == 6);

    assert(bob.joinRoom(roomCode));
    assert(waitUntil(
        [&] {
            const RemoteView view = bob.snapshot();
            return view.room.has_value()
                && view.room->roomCode == roomCode;
        },
        5s));

    assert(alice.sit(0));
    assert(bob.sit(1));
    assert(alice.setReady(true));
    assert(bob.setReady(true));
    assert(waitUntil([&] {
               const RemoteView a = alice.snapshot();
               const RemoteView b = bob.snapshot();
               return a.room.has_value() && b.room.has_value()
                   && a.room->seats.size() == 2
                   && roomHasSeat(a, a.playerId, true, true)
                   && roomHasSeat(b, b.playerId, true, true);
           },
           5s));

    assert(alice.startGame());
    assert(waitUntil([&] {
               const RemoteView a = alice.snapshot();
               const RemoteView b = bob.snapshot();
               return a.table.has_value() && b.table.has_value()
                   && a.table->table.players.size() == 2
                   && b.table->table.players.size() == 2;
           },
           5s));

    const std::uint64_t firstHand = alice.snapshot().table->meta.handId;
    std::uint64_t actedHandA = 0;
    std::uint64_t actedSeqA = 0;
    std::uint64_t actedHandB = 0;
    std::uint64_t actedSeqB = 0;
    const auto playDeadline = std::chrono::steady_clock::now() + 10s;
    while (std::chrono::steady_clock::now() < playDeadline) {
        const auto tryAct = [](RemoteSession& session, std::uint64_t& hand,
                               std::uint64_t& seq) {
            const RemoteView view = session.snapshot();
            if (!view.table.has_value()
                || !view.table->table.awaitingHumanAction) {
                return;
            }
            if (view.table->meta.handId == hand
                && view.table->meta.tableSeq == seq) {
                return;
            }
            assert(session.submitHumanAction({CALL, 0}));
            hand = view.table->meta.handId;
            seq = view.table->meta.tableSeq;
        };
        tryAct(alice, actedHandA, actedSeqA);
        tryAct(bob, actedHandB, actedSeqB);

        const RemoteView a = alice.snapshot();
        const RemoteView b = bob.snapshot();
        if (a.table.has_value() && b.table.has_value()
            && a.table->table.roundEnded && b.table->table.roundEnded) {
            break;
        }
        std::this_thread::sleep_for(2ms);
    }

    assert(waitUntil([&] {
               const RemoteView view = alice.snapshot();
               return view.table.has_value() && view.table->table.roundEnded
                   && view.handResult.has_value();
           },
           5s));
    const RemoteView settled = alice.snapshot();
    assert(settled.handResult->handId == firstHand);
    assert(settled.handResult->result.settled);

    // 结算阶段断线重连：resync 必须补发 hand_result。
    const std::uint64_t settledAliceId = alice.snapshot().playerId;
    const std::string settledToken = alice.snapshot().sessionToken;
    alice.close();
    assert(waitUntil([&] {
               return roomHasSeat(bob.snapshot(), settledAliceId, false, true);
           },
           5s));
    assert(alice.connect("127.0.0.1", port, &connectError));
    assert(alice.sendResume(settledToken));
    assert(waitUntil([&] {
               const RemoteView view = alice.snapshot();
               return view.phase == SessionPhase::InRoom
                   && view.room.has_value()
                   && view.room->phase == protocol::RoomPhase::Settled
                   && view.table.has_value()
                   && view.handResult.has_value();
           },
           5s));
    assert(alice.snapshot().handResult->handId == firstHand);

    // 房主开始下一手。
    assert(alice.nextRound());
    assert(waitUntil([&] {
               const RemoteView a = alice.snapshot();
               const RemoteView b = bob.snapshot();
               return a.table.has_value() && b.table.has_value()
                   && a.table->meta.handId > firstHand
                   && b.table->meta.handId > firstHand;
           },
           5s));

    // 断线后使用 token 重连并拿到 resync。
    const std::uint64_t aliceId = alice.snapshot().playerId;
    const std::string aliceToken = alice.snapshot().sessionToken;
    alice.close();
    assert(waitUntil([&] {
               return roomHasSeat(bob.snapshot(), aliceId, false, true);
           },
           5s));

    assert(alice.connect("127.0.0.1", port, &connectError));
    assert(alice.sendResume(aliceToken));
    assert(waitUntil([&] {
               const RemoteView view = alice.snapshot();
               return view.phase == SessionPhase::InHand
                   && view.room.has_value()
                   && view.room->roomCode == roomCode
                   && view.table.has_value();
           },
           5s));
    assert(alice.snapshot().playerId == aliceId);

    server.stop();
    bob.close();
    alice.close();

    return 0;
}
