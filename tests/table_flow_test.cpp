#include "holdem/protocol/messages.h"
#include "holdem/server/table.h"

#include <cassert>
#include <chrono>
#include <functional>
#include <optional>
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

    std::size_t count(PlayerId playerId, std::string_view type) const {
        std::size_t total = 0;
        for (const auto& entry : messages) {
            if (entry.first == playerId && entry.second.type == type) {
                ++total;
            }
        }
        return total;
    }

    std::size_t countType(std::string_view type) const {
        std::size_t total = 0;
        for (const auto& entry : messages) {
            if (entry.second.type == type) ++total;
        }
        return total;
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

protocol::TableView lastView(const Outbox& outbox, PlayerId playerId) {
    const protocol::Envelope* envelope =
        outbox.last(playerId, protocol::message_type::tableView);
    assert(envelope != nullptr);
    return protocol::parsePayload<protocol::TableView>(
        *envelope, protocol::message_type::tableView);
}

PlayerId activePlayer(const Outbox& outbox,
                      const std::vector<PlayerId>& playerIds) {
    for (PlayerId id : playerIds) {
        const protocol::TableView view = lastView(outbox, id);
        if (view.table.awaitingHumanAction) return id;
    }
    return kNoPlayer;
}

TableConfig humanConfig() {
    TableConfig config;
    config.roomCode = "ABC123";
    config.mode = GameMode::Standard;
    config.rules.initialChips = 200;
    config.rules.smallBlind = 1;
    config.rules.bigBlind = 2;
    config.rules.autoRebuyRemoteOnBust = false;
    config.seats = {
        {"A", 200, SeatKind::RemoteHuman},
        {"B", 200, SeatKind::RemoteHuman},
        {"C", 200, SeatKind::RemoteHuman},
    };
    config.playerIds = {11, 22, 33};
    config.dealerIndex = 0;
    config.handId = 7;
    config.seed = 0xBEEF1234ULL;
    config.actionTimeout = std::chrono::milliseconds(1000);
    config.botActionDelay = std::chrono::milliseconds(10);
    config.nextHandInMs = 5000;
    return config;
}

} // namespace

int main() {
    FakeClock clock;
    Outbox outbox;
    bool settledCalled = false;
    TableResult settledResult;

    TableActor actor(
        humanConfig(),
        [&](PlayerId playerId, const protocol::Envelope& envelope) {
            outbox.messages.emplace_back(playerId, envelope);
        },
        [&](const TableResult& result) {
            settledCalled = true;
            settledResult = result;
        });

    actor.start(clock.value);
    assert(actor.isInHand());
    assert(!actor.isSettled());
    assert(actor.handId() == 7);
    assert(actor.tableSeq() == 1);
    assert(actor.turnSeq() == 1);
    assert(outbox.countType(protocol::message_type::tableView) == 3);

    // 每个座位只看到自己的底牌；只有行动座位拿到 decision。
    for (PlayerId id : {PlayerId{11}, PlayerId{22}, PlayerId{33}}) {
        const protocol::TableView view = lastView(outbox, id);
        assert(view.meta.roomCode == "ABC123");
        assert(view.meta.handId == 7);
        assert(view.meta.tableSeq == 1);
        assert(view.meta.turnSeq == 1);
        const int viewer = view.table.humanPlayerIndex;
        assert(viewer >= 0);
        for (std::size_t i = 0; i < view.table.players.size(); ++i) {
            const PlayerSnapshot& player = view.table.players[i];
            if (static_cast<int>(i) == viewer) {
                assert(player.cards[0].visible);
            } else {
                assert(!player.cards[0].visible);
                assert(player.cards[0].rank == -1);
            }
        }
        if (view.table.awaitingHumanAction) {
            assert(view.meta.actionDeadlineMs > 0);
        }
    }

    const PlayerId firstActive = activePlayer(outbox, {11, 22, 33});
    assert(firstActive != kNoPlayer);
    const PlayerId inactive = firstActive == 11 ? 22 : 11;
    const std::uint64_t turn = actor.turnSeq();

    expectError(protocol::ErrorCode::NotYourTurn, "out of turn",
                [&] {
                    actor.submitAction(inactive, 7, turn, CALL, 0, "bad", clock.value);
                });
    expectError(protocol::ErrorCode::StaleTurn, "wrong hand",
                [&] {
                    actor.submitAction(firstActive, 6, turn, CALL, 0, "bad2", clock.value);
                });
    expectError(protocol::ErrorCode::StaleTurn, "wrong turn",
                [&] {
                    actor.submitAction(firstActive, 7, turn + 1, CALL, 0, "bad3", clock.value);
                });

    const std::uint64_t seqBefore = actor.tableSeq();
    const std::size_t viewsBefore =
        outbox.countType(protocol::message_type::tableView);
    actor.submitAction(firstActive, 7, turn, CALL, 0, "req-1", clock.value);
    assert(actor.tableSeq() > seqBefore);
    assert(outbox.count(firstActive, protocol::message_type::actionAck) == 1);
    assert(outbox.countType(protocol::message_type::tableView) > viewsBefore);

    const std::uint64_t seqAfter = actor.tableSeq();
    const std::size_t viewsAfter =
        outbox.countType(protocol::message_type::tableView);
    // 重复 request id 只重发 ack，不重复执行，也不重新广播。
    actor.submitAction(firstActive, 7, turn, CALL, 0, "req-1", clock.value);
    assert(actor.tableSeq() == seqAfter);
    assert(outbox.countType(protocol::message_type::tableView) == viewsAfter);
    assert(outbox.count(firstActive, protocol::message_type::actionAck) == 2);

    // request id 只在玩家内部去重；不同玩家使用相同字符串仍应执行。
    {
        const PlayerId secondActive = activePlayer(outbox, {11, 22, 33});
        assert(secondActive != kNoPlayer);
        assert(secondActive != firstActive);
        const std::uint64_t beforeSecond = actor.tableSeq();
        actor.submitAction(secondActive, 7, actor.turnSeq(), CALL, 0,
                           "req-1", clock.value);
        assert(actor.tableSeq() > beforeSecond);
        assert(outbox.count(secondActive,
                            protocol::message_type::actionAck) == 1);
    }

    // 继续用 CALL/CHECK 打完这手牌。
    int steps = 0;
    PlayerId lastPlayer = kNoPlayer;
    std::uint64_t lastTurn = 0;
    std::string lastRequest;
    while (!actor.isSettled() && steps++ < 100) {
        const PlayerId active = activePlayer(outbox, {11, 22, 33});
        assert(active != kNoPlayer);
        lastPlayer = active;
        lastTurn = actor.turnSeq();
        lastRequest = "auto-" + std::to_string(steps);
        actor.submitAction(active, actor.handId(), lastTurn, CALL, 0,
                           lastRequest, clock.value);
    }
    assert(actor.isSettled());
    assert(steps < 100);
    assert(settledCalled);
    assert(settledResult.result.settled);
    assert(settledResult.playerIds == std::vector<PlayerId>({11, 22, 33}));
    assert(settledResult.chips.size() == 3);
    assert(outbox.countType(protocol::message_type::handResult) == 3);

    const std::optional<protocol::TableView> finalView =
        actor.tableViewFor(22);
    assert(finalView.has_value());
    assert(finalView->table.roundEnded);
    assert(!actor.tableViewFor(999).has_value());

    // 结算后重放最后一个动作，仍应返回原 ACK。
    const std::size_t acksBeforeReplay =
        outbox.count(lastPlayer, protocol::message_type::actionAck);
    actor.submitAction(lastPlayer, actor.handId(), lastTurn, CALL, 0,
                       lastRequest, clock.value);
    assert(outbox.count(lastPlayer, protocol::message_type::actionAck)
           == acksBeforeReplay + 1);

    expectError(protocol::ErrorCode::InvalidRoomState, "action after settle",
                [&] {
                    actor.submitAction(11, actor.handId(), actor.turnSeq(), CALL,
                                       0, "late", clock.value);
                });

    // 超时自动行动：1s 前不动作，到点后 Check/Fold。
    {
        FakeClock timeoutClock;
        Outbox timeoutOutbox;
        TableConfig config = humanConfig();
        config.playerIds = {11, 22};
        config.seats = {
            {"A", 200, SeatKind::RemoteHuman},
            {"B", 200, SeatKind::RemoteHuman},
        };
        config.actionTimeout = std::chrono::milliseconds(1000);
        TableActor timeoutActor(
            config,
            [&](PlayerId id, const protocol::Envelope& envelope) {
                timeoutOutbox.messages.emplace_back(id, envelope);
            },
            [](const TableResult&) {});
        timeoutActor.start(timeoutClock.value);
        const std::uint64_t before = timeoutActor.tableSeq();
        timeoutClock.value += std::chrono::milliseconds(999);
        timeoutActor.tick(timeoutClock.value);
        assert(timeoutActor.tableSeq() == before);
        timeoutClock.value += std::chrono::milliseconds(1);
        timeoutActor.tick(timeoutClock.value);
        assert(timeoutActor.tableSeq() > before);
    }

    // Bot 延迟：未到时间不行动，到点后由 TableActor 推进。
    {
        FakeClock botClock;
        Outbox botOutbox;
        TableConfig config;
        config.roomCode = "BOT123";
        config.mode = GameMode::Standard;
        config.rules.initialChips = 200;
        config.seats = {
            {"Bot", 200, SeatKind::Bot},
            {"Human", 200, SeatKind::RemoteHuman},
        };
        config.playerIds = {kBotIdBase, 22};
        config.dealerIndex = 0;  // 单挑：dealer/SB = 座位 0，翻前 bot 先行动
        config.handId = 1;
        config.seed = 0x2222;
        config.botActionDelay = std::chrono::milliseconds(10);
        TableActor botActor(
            config,
            [&](PlayerId id, const protocol::Envelope& envelope) {
                botOutbox.messages.emplace_back(id, envelope);
            },
            [](const TableResult&) {});
        botActor.start(botClock.value);
        const std::uint64_t before = botActor.tableSeq();
        assert(botOutbox.countType(protocol::message_type::tableView) == 1);
        botClock.value += std::chrono::milliseconds(9);
        botActor.tick(botClock.value);
        assert(botActor.tableSeq() == before);
        botClock.value += std::chrono::milliseconds(1);
        botActor.tick(botClock.value);
        assert(botActor.tableSeq() > before);
    }

    return 0;
}
