#include "game.h"
#include "assistant.h"

#include <cassert>
#include <cstddef>
#include <stdexcept>
#include <vector>

namespace {

constexpr int kPlayerCount = 3;
constexpr int kStartingChips = 200;

std::vector<SeatSpec> threeRemoteSeats() {
    return {
        {"Alice", kStartingChips, SeatKind::RemoteHuman},
        {"Bob", kStartingChips, SeatKind::RemoteHuman},
        {"Carol", kStartingChips, SeatKind::RemoteHuman},
    };
}

void assertSeatProjection(const Game<CARDNUM>& game, int viewer) {
    const TableSnapshot view = game.snapshotForSeat(viewer);
    assert(view.humanPlayerIndex == viewer);
    assert(view.players.size() == static_cast<std::size_t>(kPlayerCount));

    const int activeSeat = game.activeSeat();
    const bool viewerActs = activeSeat >= 0 && activeSeat == viewer;

    for (std::size_t i = 0; i < view.players.size(); ++i) {
        const PlayerSnapshot& player = view.players[i];
        const bool isViewer = static_cast<int>(i) == viewer;
        assert(player.human == isViewer);
        assert(player.cards.size() == 2);

        if (!game.isEnd() && isViewer) {
            assert(player.cards[0].visible);
            assert(player.cards[0].rank >= 0);
            assert(player.cards[0].suit >= 0);
            assert(player.handType.has_value());
        } else if (!game.isEnd()) {
            assert(!player.cards[0].visible);
            assert(player.cards[0].rank == -1);
            assert(player.cards[0].suit == -1);
            assert(!player.handType.has_value());
        }
    }

    if (viewerActs) {
        assert(view.awaitingHumanAction);
        assert(!view.decision.legalActions.empty());
        assert(view.decision.playerIndex == viewer);
    } else {
        assert(!view.awaitingHumanAction);
        assert(view.decision.legalActions.empty());
        assert(view.decision.playerIndex == -1);
    }
}

void driveToEnd(Game<CARDNUM>& game, int foldSeat) {
    int actions = 0;
    while (!game.isEnd() && actions++ < 128) {
        const int active = game.activeSeat();
        assert(active >= 0);
        if (active == foldSeat) {
            game.submitActionForSeat(active, {FOLD, 0});
        } else {
            game.submitActionForSeat(active, {CALL, 0});
        }
    }
    assert(game.isEnd());
}

} // namespace

int main() {
    TableRules rules;
    rules.initialChips = kStartingChips;

    Game<CARDNUM> game(rules, threeRemoteSeats(), 2, 0x5EED1234ULL, -1);

    // 手牌进行中：每个座位只能看到自己的底牌和决策。
    for (int seat = 0; seat < kPlayerCount; ++seat) {
        assertSeatProjection(game, seat);
    }

    // 无本地座位的旁观视角看不到任何人的底牌。
    const TableSnapshot spectator = game.snapshotForSeat(-1);
    assert(spectator.humanPlayerIndex == -1);
    for (const PlayerSnapshot& player : spectator.players) {
        assert(!player.human);
        assert(!player.cards[0].visible);
        assert(player.cards[0].rank == -1);
        assert(!player.handType.has_value());
    }
    assert(!spectator.awaitingHumanAction);
    assert(spectator.decision.legalActions.empty());

    // 非行动座位不能提交动作。
    const int active = game.activeSeat();
    assert(active >= 0);
    bool rejectedForeignAction = false;
    try {
        game.submitActionForSeat((active + 1) % kPlayerCount, {CALL, 0});
    } catch (const Error&) {
        rejectedForeignAction = true;
    }
    assert(rejectedForeignAction);

    // 远程座位不能被引擎内部的 Bot 推进路径驱动。
    bool rejectedBotAdvance = false;
    try {
        game.advanceBot();
    } catch (const Error&) {
        rejectedBotAdvance = true;
    }
    assert(rejectedBotAdvance);

    RemotePlayer<CARDNUM> remote("Remote", kStartingChips);
    bool rejectedDirectAction = false;
    try {
        gameInfo<CARDNUM> info{};
        int amount = 0;
        (void)remote.makeAction(info, amount);
    } catch (const std::logic_error&) {
        rejectedDirectAction = true;
    }
    assert(rejectedDirectAction);

    driveToEnd(game, -1);

    // 摊牌后：未弃牌者的底牌对所有视角可见；弃牌者只在自己视角可见。
    for (int viewer = -1; viewer < kPlayerCount; ++viewer) {
        const TableSnapshot view = game.snapshotForSeat(viewer);
        for (std::size_t i = 0; i < view.players.size(); ++i) {
            const PlayerSnapshot& player = view.players[i];
            const bool own = viewer >= 0 && static_cast<int>(i) == viewer;
            if (own) {
                assert(player.cards[0].visible);
                assert(player.cards[0].rank >= 0);
                assert(player.handType.has_value());
            } else {
                assert(player.cards[0].visible == !player.folded);
                if (!player.folded) {
                    assert(player.cards[0].rank >= 0);
                    assert(player.handType.has_value());
                } else {
                    assert(player.cards[0].rank == -1);
                    assert(!player.handType.has_value());
                }
            }
        }
        assert(!view.awaitingHumanAction);
    }

    // 弃牌者仍能看到自己的底牌，但其他视角看不到。
    Game<CARDNUM> foldedGame(rules, threeRemoteSeats(), 2, 0x5EED5678ULL, -1);
    const int foldedSeat = foldedGame.activeSeat();
    assert(foldedSeat >= 0);
    foldedGame.submitActionForSeat(foldedSeat, {FOLD, 0});
    driveToEnd(foldedGame, -1);

    const TableSnapshot foldedView = foldedGame.snapshotForSeat(foldedSeat);
    assert(foldedView.players[foldedSeat].folded);
    assert(foldedView.players[foldedSeat].cards[0].visible);
    assert(foldedView.players[foldedSeat].handType.has_value());

    for (int viewer = -1; viewer < kPlayerCount; ++viewer) {
        if (viewer == foldedSeat) continue;
        const TableSnapshot view = foldedGame.snapshotForSeat(viewer);
        assert(!view.players[foldedSeat].cards[0].visible);
        assert(!view.players[foldedSeat].handType.has_value());
    }

    // 2 人局一人弃牌：只剩一个未弃牌玩家，不进入比牌，赢家不亮牌。
    {
        std::vector<SeatSpec> twoSeats = {
            {"WinnerSeat", 200, SeatKind::RemoteHuman},
            {"FolderSeat", 200, SeatKind::RemoteHuman},
        };
        Game<CARDNUM> loneWinner(
            rules, twoSeats, 1, 0x5EED9ABCULL, -1);
        const int foldSeat = loneWinner.activeSeat();
        const int winnerSeat = 1 - foldSeat;
        loneWinner.submitActionForSeat(foldSeat, {FOLD, 0});
        assert(loneWinner.isEnd());

        const TableSnapshot foldView =
            loneWinner.snapshotForSeat(foldSeat);
        assert(foldView.players[foldSeat].cards[0].visible);
        assert(!foldView.players[winnerSeat].cards[0].visible);
        assert(!foldView.players[winnerSeat].handType.has_value());

        const TableSnapshot winnerView =
            loneWinner.snapshotForSeat(winnerSeat);
        assert(winnerView.players[winnerSeat].cards[0].visible);
        assert(winnerView.players[winnerSeat].handType.has_value());
        assert(!winnerView.players[foldSeat].cards[0].visible);

        const TableSnapshot spectator = loneWinner.snapshotForSeat(-1);
        assert(!spectator.players[foldSeat].cards[0].visible);
        assert(!spectator.players[winnerSeat].cards[0].visible);
        assert(!spectator.players[winnerSeat].handType.has_value());
    }

    return 0;
}
