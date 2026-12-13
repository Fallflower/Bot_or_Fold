#include "holdem/protocol/messages.h"
#include "holdem/server/room.h"

#include <cassert>
#include <chrono>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace holdem;
using namespace holdem::server;

struct FakeClock {
    TimePoint value{};
    FakeClock() : value(TimePoint{} + std::chrono::seconds(100)) {}

    void advance(std::chrono::milliseconds duration) {
        value += duration;
    }
};

struct Outbox {
    std::vector<std::pair<PlayerId, protocol::Envelope>> messages;

    const protocol::Envelope* last(PlayerId playerId,
                                   std::string_view type) const {
        for (auto it = messages.rbegin(); it != messages.rend(); ++it) {
            if (it->first == playerId && it->second.type == type) {
                return &it->second;
            }
        }
        return nullptr;
    }
};

void expectError(protocol::ErrorCode expected, const char* what,
                 const std::function<void()>& action) {
    bool caught = false;
    try {
        action();
    } catch (const protocol::ProtocolError& error) {
        caught = true;
        assert(error.code() == expected);
    }
    if (!caught) {
        throw std::runtime_error(std::string("expected ProtocolError: ")
                                 + what);
    }
}

protocol::RoomConfig configFor(int maxSeats, bool fillWithBots = false) {
    protocol::RoomConfig config;
    config.mode = GameMode::Standard;
    config.maxSeats = maxSeats;
    config.startingChips = 200;
    config.fillWithBots = fillWithBots;
    return config;
}

struct TestRoom {
    FakeClock clock;
    Outbox outbox;
    RoomOptions options;
    std::unique_ptr<Room> room;

    TestRoom(int maxSeats, bool fillWithBots = false,
             PlayerId owner = 1, const std::string& ownerName = "Alice")
        : room(std::make_unique<Room>(
              "4821", owner, ownerName, configFor(maxSeats, fillWithBots),
              options,
              [this](PlayerId playerId, const protocol::Envelope& envelope) {
                  outbox.messages.emplace_back(playerId, envelope);
              },
              [this] { return clock.value; })) {}
};

protocol::RoomState lastState(const Outbox& outbox, PlayerId playerId) {
    const protocol::Envelope* envelope =
        outbox.last(playerId, protocol::message_type::roomState);
    assert(envelope != nullptr);
    return protocol::parsePayload<protocol::RoomState>(
        *envelope, protocol::message_type::roomState);
}

protocol::TableView lastTableView(const Outbox& outbox, PlayerId playerId) {
    const protocol::Envelope* envelope =
        outbox.last(playerId, protocol::message_type::tableView);
    assert(envelope != nullptr);
    return protocol::parsePayload<protocol::TableView>(
        *envelope, protocol::message_type::tableView);
}

} // namespace

int main() {
    // 座位切换、准备与取消准备的冷却规则。
    {
        TestRoom test(9);
        Room& room = *test.room;
        room.join(2, "Bob");
        room.join(3, "Carol");

        room.sit(1, 0);
        room.sit(2, 1);
        room.sit(3, 2);
        assert(room.seatOf(1) == 0);

        // 首次入座后 1s 内不能换座。
        expectError(protocol::ErrorCode::RateLimited, "seat cooldown",
                    [&] { room.sit(1, 3); });
        test.clock.advance(std::chrono::milliseconds(999));
        expectError(protocol::ErrorCode::RateLimited, "seat cooldown 999ms",
                    [&] { room.sit(1, 3); });
        test.clock.advance(std::chrono::milliseconds(1));
        room.sit(1, 3);
        assert(room.seatOf(1) == 3);
        assert(room.seatOf(1) != 0);

        // 换座本身也开启 1s 冷却。
        expectError(protocol::ErrorCode::RateLimited, "switch cooldown",
                    [&] { room.sit(1, 4); });
        test.clock.advance(std::chrono::milliseconds(1000));

        room.setReady(1, true);
        assert(lastState(test.outbox, 1).seats.size() == 3);

        // 已准备不可换座。
        expectError(protocol::ErrorCode::InvalidRoomState,
                    "switch while ready", [&] { room.sit(1, 4); });

        // 准备后 1s 内不可取消。
        expectError(protocol::ErrorCode::RateLimited,
                    "ready cancel cooldown",
                    [&] { room.setReady(1, false); });
        test.clock.advance(std::chrono::milliseconds(1000));
        room.setReady(1, false);

        // 取消准备后 2s 内不可再次准备。
        expectError(protocol::ErrorCode::RateLimited,
                    "re-ready cooldown", [&] { room.setReady(1, true); });
        test.clock.advance(std::chrono::milliseconds(1999));
        expectError(protocol::ErrorCode::RateLimited,
                    "re-ready cooldown 1999ms",
                    [&] { room.setReady(1, true); });
        test.clock.advance(std::chrono::milliseconds(1));
        room.setReady(1, true);

        // 重复准备是幂等的，不会刷新冷却。
        room.setReady(1, true);

        room.join(4, "Dave");
        expectError(protocol::ErrorCode::SeatTaken, "occupied seat",
                    [&] { room.sit(4, 1); });
        expectError(protocol::ErrorCode::Unauthorized, "not a member",
                    [&] { room.sit(99, 5); });
    }

    // 准备状态下不能直接站起；取消准备后可以站起并重新入座。
    {
        TestRoom test(9);
        Room& room = *test.room;
        room.join(2, "Bob");
        room.sit(2, 1);
        room.setReady(2, true);
        expectError(protocol::ErrorCode::InvalidRoomState,
                    "stand while ready", [&] { room.stand(2); });
        test.clock.advance(std::chrono::milliseconds(1000));
        room.setReady(2, false);
        room.stand(2);
        assert(room.seatOf(2) == -1);
        room.sit(2, 2);
        assert(room.seatOf(2) == 2);
    }

    // 站起再入座不能绕过换座冷却。
    {
        TestRoom test(9);
        Room& room = *test.room;
        room.join(2, "Bob");
        room.sit(2, 1);
        test.clock.advance(std::chrono::milliseconds(500));
        room.stand(2);
        expectError(protocol::ErrorCode::RateLimited,
                    "stand cannot bypass seat cooldown",
                    [&] { room.sit(2, 2); });
        test.clock.advance(std::chrono::milliseconds(500));
        room.sit(2, 2);
        assert(room.seatOf(2) == 2);
    }

    // 离开再加入同一房间不能重置冷却。
    {
        TestRoom test(9);
        Room& room = *test.room;
        room.join(2, "Bob");
        room.sit(2, 1);
        test.clock.advance(std::chrono::milliseconds(500));
        room.leave(2);
        room.join(2, "Bob");
        expectError(protocol::ErrorCode::RateLimited,
                    "rejoin cannot bypass seat cooldown",
                    [&] { room.sit(2, 2); });
        test.clock.advance(std::chrono::milliseconds(500));
        room.sit(2, 2);
        assert(room.seatOf(2) == 2);
    }

    // 房主建房自动入座并准备；未入座/未准备不能开局；
    // 显式开局会移除未准备、未入座和未连接的成员。
    {
        TestRoom test(9);
        Room& room = *test.room;
        room.autoSeatOwner();
        assert(room.seatOf(1) == 0);
        const protocol::RoomState autoSeated = room.state();
        assert(autoSeated.seats.size() == 1);
        assert(autoSeated.seats[0].playerId == 1);
        assert(autoSeated.seats[0].ready);

        room.setReady(1, false);
        expectError(protocol::ErrorCode::InvalidRoomState,
                    "owner not ready", [&] { room.startGame(1); });
        test.clock.advance(std::chrono::milliseconds(2000));
        room.setReady(1, true);
        test.clock.advance(std::chrono::milliseconds(1000));
        room.setReady(1, false);
        room.stand(1);
        expectError(protocol::ErrorCode::InvalidRoomState,
                    "owner not seated", [&] { room.startGame(1); });

        // 重新入座；Bob/Eve 已准备，Carol 未入座，Dave 已入座但未准备。
        room.sit(1, 0);
        test.clock.advance(std::chrono::milliseconds(2000));
        room.setReady(1, true);
        room.join(2, "Bob");
        room.sit(2, 1);
        room.setReady(2, true);
        room.join(3, "Carol");
        room.join(4, "Dave");
        room.sit(4, 2);
        room.join(5, "Eve");
        room.sit(5, 3);
        room.setReady(5, true);

        room.startGame(1);
        assert(room.phase() == protocol::RoomPhase::InHand);
        assert(!room.hasMember(3));
        assert(!room.hasMember(4));
        assert(room.hasMember(2));
        assert(room.hasMember(5));
        const protocol::TableView view = lastTableView(test.outbox, 2);
        assert(view.table.players.size() == 3);
        assert(test.outbox.last(3, protocol::message_type::tableView) == nullptr);
        assert(test.outbox.last(4, protocol::message_type::tableView) == nullptr);
    }

    // 开局条件：至少两名已准备且连接的真人；只有房主可以开始。
    {
        TestRoom test(9);
        Room& room = *test.room;
        room.join(2, "Bob");
        room.sit(1, 0);
        room.sit(2, 1);
        room.setReady(1, true);
        expectError(protocol::ErrorCode::InvalidRoomState,
                    "one ready player", [&] { room.startGame(1); });

        room.setReady(2, true);
        expectError(protocol::ErrorCode::Unauthorized,
                    "non-owner start", [&] { room.startGame(2); });
        room.startGame(1);
        assert(room.phase() == protocol::RoomPhase::InHand);

        const protocol::TableView view1 = lastTableView(test.outbox, 1);
        const protocol::TableView view2 = lastTableView(test.outbox, 2);
        assert(view1.table.players.size() == 2);
        assert(view2.table.players.size() == 2);
        assert(view1.table.players[0].cards[0].visible);
        assert(!view1.table.players[1].cards[0].visible);

        // 牌局进行中禁止换座/准备/再次开始。
        expectError(protocol::ErrorCode::InvalidRoomState,
                    "sit during hand", [&] { room.sit(1, 5); });
        expectError(protocol::ErrorCode::InvalidRoomState,
                    "ready during hand", [&] { room.setReady(1, false); });
        expectError(protocol::ErrorCode::InvalidRoomState,
                    "start during hand", [&] { room.startGame(1); });
    }

    // 手牌进行中断线不应破坏房间调度；超过重连宽限后由 tick 清理。
    {
        TestRoom test(4);
        Room& room = *test.room;
        room.autoSeatOwner();
        room.join(2, "Bob");
        room.sit(2, 1);
        room.setReady(2, true);
        room.startGame(1);
        room.disconnect(2);
        test.clock.advance(std::chrono::seconds(61));
        room.tick(test.clock.value);
        assert(room.phase() != protocol::RoomPhase::Closed);
    }

    // 2–9 人均可开局，9 人桌必须真正创建 9 个座位。
    {
        TestRoom test(9);
        Room& room = *test.room;
        for (PlayerId id = 2; id <= 9; ++id) {
            room.join(id, "P" + std::to_string(id));
        }
        for (int seat = 0; seat < 9; ++seat) {
            room.sit(static_cast<PlayerId>(seat + 1), seat);
        }
        for (PlayerId id = 1; id <= 9; ++id) {
            room.setReady(id, true);
        }
        room.startGame(1);
        const protocol::TableView view = lastTableView(test.outbox, 5);
        assert(view.table.players.size() == 9);
        assert(view.table.humanPlayerIndex >= 0);
    }

    // fillWithBots 会补齐空座位，但仍要求两名真人才能开局。
    {
        TestRoom test(4, true);
        Room& room = *test.room;
        room.join(2, "Bob");
        room.sit(1, 0);
        room.sit(2, 1);
        room.setReady(1, true);
        expectError(protocol::ErrorCode::InvalidRoomState,
                    "bots cannot replace the second human",
                    [&] { room.startGame(1); });
        room.setReady(2, true);
        room.startGame(1);
        assert(room.phase() == protocol::RoomPhase::InHand);
        const protocol::TableView view = lastTableView(test.outbox, 1);
        assert(view.table.players.size() == 4);
        const protocol::RoomState state = lastState(test.outbox, 1);
        int bots = 0;
        for (const protocol::RoomSeat& seat : state.seats) {
            if (seat.isBot) ++bots;
        }
        assert(bots == 2);
    }

    // 跨手/补码/重买累计筹码受桌子总量上限约束。
    {
        RoomOptions options;
        options.maxTableChips = 1000;
        Room room(
            "LIMIT1", 1, "Alice", configFor(6, true), options,
            [](PlayerId, const protocol::Envelope&) {},
            [] { return TimePoint{} + std::chrono::seconds(100); });
        room.join(2, "Bob");
        room.sit(1, 0);
        room.sit(2, 1);
        room.setReady(1, true);
        room.setReady(2, true);
        bool rejected = false;
        try {
            room.startGame(1);
        } catch (const protocol::ProtocolError& error) {
            rejected = error.code() == protocol::ErrorCode::RoomFull;
        }
        assert(rejected);
        assert(room.phase() == protocol::RoomPhase::Waiting);
    }

    // 筹码不足时下一手坐出，手动重买后可重新准备并开局。
    {
        RoomOptions options;
        options.actionTimeout = std::chrono::milliseconds(0);
        options.nextHandDelay = std::chrono::milliseconds(10000);
        options.seedBase = 0x777;
        FakeClock clock;
        Outbox outbox;
        protocol::RoomConfig config = configFor(2);
        config.startingChips = 2;
        Room room(
            "4821", 1, "Alice", config, options,
            [&](PlayerId id, const protocol::Envelope& envelope) {
                outbox.messages.emplace_back(id, envelope);
            },
            [&] { return clock.value; });
        room.join(2, "Bob");
        room.sit(1, 0);
        room.sit(2, 1);
        room.setReady(1, true);
        room.setReady(2, true);
        room.startGame(1);
        // 双方全部跟注到摊牌，确保输家筹码真正归零（而不是弃牌剩 1）。
        for (int guard = 0;
             guard < 32 && room.phase() == protocol::RoomPhase::InHand;
             ++guard) {
            bool acted = false;
            for (PlayerId id : {PlayerId{1}, PlayerId{2}}) {
                const protocol::TableView view = lastTableView(outbox, id);
                if (!view.table.awaitingHumanAction) continue;
                room.submitAction(id, view.meta.handId, view.meta.turnSeq,
                                  CALL, 0, "");
                acted = true;
                break;
            }
            if (!acted) break;
        }
        assert(room.phase() == protocol::RoomPhase::Settled);
        bool sawZeroChips = false;
        for (PlayerId id : {PlayerId{1}, PlayerId{2}}) {
            const protocol::TableView view = lastTableView(outbox, id);
            for (const PlayerSnapshot& player : view.table.players) {
                if (player.chips == 0) sawZeroChips = true;
            }
        }
        assert(sawZeroChips);

        const protocol::RoomState settled = lastState(outbox, 1);
        PlayerId sittingOutId = kNoPlayer;
        PlayerId activeId = kNoPlayer;
        for (const protocol::RoomSeat& seat : settled.seats) {
            if (seat.sittingOut) sittingOutId = seat.playerId;
            else activeId = seat.playerId;
        }
        assert(sittingOutId != kNoPlayer);
        assert(activeId != kNoPlayer);

        expectError(protocol::ErrorCode::InvalidRoomState,
                    "ready while sitting out",
                    [&] { room.setReady(sittingOutId, true); });
        room.rebuy(sittingOutId);
        const protocol::RoomState rebought = lastState(outbox, 1);
        for (const protocol::RoomSeat& seat : rebought.seats) {
            if (seat.playerId == sittingOutId) {
                assert(!seat.sittingOut);
                assert(!seat.ready);
            }
        }
        room.setReady(sittingOutId, true);
        room.nextHand(1);
        assert(room.phase() == protocol::RoomPhase::InHand);
        const protocol::TableView view = lastTableView(outbox, 1);
        assert(view.table.players.size() == 2);
    }

    // 断线/重连与宽限期坐出。
    {
        RoomOptions options;
        options.reconnectGrace = std::chrono::milliseconds(0);
        FakeClock clock;
        Outbox outbox;
        Room room(
            "4821", 1, "Alice", configFor(9), options,
            [&](PlayerId id, const protocol::Envelope& envelope) {
                outbox.messages.emplace_back(id, envelope);
            },
            [&] { return clock.value; });
        room.join(2, "Bob");
        room.join(3, "Carol");
        room.sit(1, 0);
        room.sit(2, 1);
        room.sit(3, 2);
        room.disconnect(2);
        assert(!lastState(outbox, 1).seats[1].connected);
        room.reconnect(2);
        assert(lastState(outbox, 1).seats[1].connected);

        room.disconnect(2);
        room.tick(clock.value);
        assert(room.seatOf(2) == -1);
        assert(!room.hasMember(2));

        // 房主断线宽限到期后转移给仍在房间的真人；最后一人离开后关闭。
        room.disconnect(1);
        room.tick(clock.value);
        assert(room.hasMember(3));
        assert(!room.hasMember(1));
        assert(room.ownerId() == 3);
        room.disconnect(3);
        room.tick(clock.value);
        assert(room.closed());
        assert(!room.hasMember(3));
    }

    // 行动超时自动推进、结算、房主开始下一手。
    {
        RoomOptions options;
        options.actionTimeout = std::chrono::milliseconds(0);
        options.nextHandDelay = std::chrono::milliseconds(5000);
        options.seedBase = 0x1234;
        FakeClock clock;
        Outbox outbox;
        Room room(
            "4821", 1, "Alice", configFor(9), options,
            [&](PlayerId id, const protocol::Envelope& envelope) {
                outbox.messages.emplace_back(id, envelope);
            },
            [&] { return clock.value; });
        room.join(2, "Bob");
        room.sit(1, 0);
        room.sit(2, 1);
        room.setReady(1, true);
        room.setReady(2, true);
        room.startGame(1);
        assert(room.phase() == protocol::RoomPhase::InHand);
        const std::uint64_t firstHand =
            lastTableView(outbox, 1).meta.handId;

        int ticks = 0;
        while (room.phase() == protocol::RoomPhase::InHand && ticks++ < 200) {
            room.tick(clock.value);
        }
        assert(room.phase() == protocol::RoomPhase::Settled);
        assert(ticks < 200);

        expectError(protocol::ErrorCode::Unauthorized,
                    "non-owner next hand", [&] { room.nextHand(2); });
        room.nextHand(1);
        assert(room.phase() == protocol::RoomPhase::InHand);
        const std::uint64_t secondHand =
            lastTableView(outbox, 1).meta.handId;
        assert(secondHand > firstHand);
    }

    // 结算后按 nextHandDelay 自动开始下一手。
    {
        RoomOptions options;
        options.actionTimeout = std::chrono::milliseconds(0);
        options.nextHandDelay = std::chrono::milliseconds(1);
        options.seedBase = 0x777;
        FakeClock clock;
        Outbox outbox;
        Room room(
            "4821", 1, "Alice", configFor(9), options,
            [&](PlayerId id, const protocol::Envelope& envelope) {
                outbox.messages.emplace_back(id, envelope);
            },
            [&] { return clock.value; });
        room.join(2, "Bob");
        room.sit(1, 0);
        room.sit(2, 1);
        room.setReady(1, true);
        room.setReady(2, true);
        room.startGame(1);
        const std::uint64_t firstHand =
            lastTableView(outbox, 1).meta.handId;

        int iterations = 0;
        while (iterations++ < 500) {
            clock.advance(std::chrono::milliseconds(1));
            room.tick(clock.value);
            if (room.phase() == protocol::RoomPhase::InHand
                && lastTableView(outbox, 1).meta.handId > firstHand) {
                break;
            }
        }
        assert(iterations < 500);
        assert(room.phase() == protocol::RoomPhase::InHand);
        assert(lastTableView(outbox, 1).meta.handId > firstHand);
    }

    return 0;
}
