#include "game.h"

#include <cassert>
#include <cstddef>
#include <vector>

namespace {

constexpr int kPlayerCount = 3;
constexpr int kStartingChips = 200;
constexpr std::uint64_t kSeed = 0xC0FFEE123456789ULL;

std::vector<SeatSpec> botSeats() {
    return {
        {"Bot1", kStartingChips, SeatKind::Bot},
        {"Bot2", kStartingChips, SeatKind::Bot},
        {"Bot3", kStartingChips, SeatKind::Bot},
    };
}

void assertSameDisplayData(const PlayerSnapshot& a, const PlayerSnapshot& b) {
    assert(a.handType.has_value() == b.handType.has_value());
    if (!a.handType.has_value()) return;
    assert(a.handType->rank == b.handType->rank);
    assert(a.handType->definingRanks == b.handType->definingRanks);
    assert(a.handType->kickerRank == b.handType->kickerRank);
    assert(a.handType->royalFlush == b.handType->royalFlush);
}

void assertSameTable(const TableSnapshot& a, const TableSnapshot& b) {
    assert(a.stateCode == b.stateCode);
    assert(a.state == b.state);
    assert(a.pot == b.pot);
    assert(a.dealerIndex == b.dealerIndex);
    assert(a.activePlayerIndex == b.activePlayerIndex);
    assert(a.humanPlayerIndex == b.humanPlayerIndex);
    assert(a.roundEnded == b.roundEnded);
    assert(a.roundSettled == b.roundSettled);
    assert(a.awaitingHumanAction == b.awaitingHumanAction);
    assert(a.decision.playerIndex == b.decision.playerIndex);
    assert(a.decision.chipsToCall == b.decision.chipsToCall);
    assert(a.decision.minRaise == b.decision.minRaise);
    assert(a.decision.maxRaise == b.decision.maxRaise);
    assert(a.decision.legalActions == b.decision.legalActions);

    assert(a.publicCards.size() == b.publicCards.size());
    for (std::size_t i = 0; i < a.publicCards.size(); ++i) {
        assert(a.publicCards[i].visible == b.publicCards[i].visible);
        assert(a.publicCards[i].rank == b.publicCards[i].rank);
        assert(a.publicCards[i].suit == b.publicCards[i].suit);
    }

    assert(a.players.size() == b.players.size());
    for (std::size_t i = 0; i < a.players.size(); ++i) {
        const PlayerSnapshot& pa = a.players[i];
        const PlayerSnapshot& pb = b.players[i];
        assert(pa.index == pb.index);
        assert(pa.position == pb.position);
        assert(pa.chips == pb.chips);
        assert(pa.committed == pb.committed);
        assert(pa.folded == pb.folded);
        assert(pa.allIn == pb.allIn);
        assert(pa.active == pb.active);
        assert(pa.human == pb.human);
        assert(pa.hasLastAction == pb.hasLastAction);
        assert(pa.lastAction.id == pb.lastAction.id);
        assert(pa.lastAction.stateCode == pb.lastAction.stateCode);
        assert(pa.lastAction.act == pb.lastAction.act);
        assert(pa.lastAction.betAmount == pb.lastAction.betAmount);

        assert(pa.cards.size() == pb.cards.size());
        for (std::size_t c = 0; c < pa.cards.size(); ++c) {
            assert(pa.cards[c].visible == pb.cards[c].visible);
            assert(pa.cards[c].rank == pb.cards[c].rank);
            assert(pa.cards[c].suit == pb.cards[c].suit);
        }
        assertSameDisplayData(pa, pb);
    }

    assert(a.sidePots.size() == b.sidePots.size());
    for (std::size_t i = 0; i < a.sidePots.size(); ++i) {
        assert(a.sidePots[i].amount == b.sidePots[i].amount);
        assert(a.sidePots[i].eligiblePlayers == b.sidePots[i].eligiblePlayers);
    }
}

void assertSameResult(const RoundResult& a, const RoundResult& b) {
    assert(a.settled == b.settled);
    assert(a.humanToppedUp == b.humanToppedUp);
    assert(a.pots.size() == b.pots.size());
    for (std::size_t i = 0; i < a.pots.size(); ++i) {
        assert(a.pots[i].amount == b.pots[i].amount);
        assert(a.pots[i].eligiblePlayers == b.pots[i].eligiblePlayers);
        assert(a.pots[i].winners == b.pots[i].winners);
        assert(a.pots[i].awards.size() == b.pots[i].awards.size());
        for (std::size_t j = 0; j < a.pots[i].awards.size(); ++j) {
            assert(a.pots[i].awards[j].playerIndex
                == b.pots[i].awards[j].playerIndex);
            assert(a.pots[i].awards[j].amount == b.pots[i].awards[j].amount);
        }
    }
    assert(a.refunds.size() == b.refunds.size());
    for (std::size_t i = 0; i < a.refunds.size(); ++i) {
        assert(a.refunds[i].playerIndex == b.refunds[i].playerIndex);
        assert(a.refunds[i].amount == b.refunds[i].amount);
    }
}

void assertSameAllSeatViews(const Game<CARDNUM>& a, const Game<CARDNUM>& b) {
    assertSameTable(a.snapshotForSeat(-1), b.snapshotForSeat(-1));
    for (int seat = 0; seat < kPlayerCount; ++seat) {
        assertSameTable(a.snapshotForSeat(seat), b.snapshotForSeat(seat));
    }
}

} // namespace

int main() {
    TableRules rules;
    rules.initialChips = kStartingChips;

    Game<CARDNUM> a(rules, botSeats(), 2, kSeed, -1);
    Game<CARDNUM> b(rules, botSeats(), 2, kSeed, -1);

    assertSameAllSeatViews(a, b);

    int turns = 0;
    while (!a.isEnd() && turns++ < 256) {
        assert(a.isBotTurn());
        assert(b.isBotTurn());
        a.advanceBot();
        b.advanceBot();
        assertSameAllSeatViews(a, b);
    }
    assert(a.isEnd());
    assert(b.isEnd());

    const RoundResult resultA = a.settleRound();
    const RoundResult resultB = b.settleRound();
    assertSameResult(resultA, resultB);
    assertSameAllSeatViews(a, b);

    a.nextRound();
    b.nextRound();
    assertSameAllSeatViews(a, b);

    return 0;
}
