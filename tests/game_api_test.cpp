#include "game.h"
#include "assistant.h"
#include <algorithm>
#include <cassert>

int main() {
    const HandTypeDisplayData pairDisplay = HandType<CARDNUM>{
        ONE_PAIR, {CARDNUM::QUEEN, CARDNUM::ACE}
    }.displayData();
    assert(pairDisplay.rank == ONE_PAIR);
    assert(pairDisplay.definingRanks.size() == 1);
    assert(pairDisplay.definingRanks[0] == static_cast<int>(CARDNUM::QUEEN));
    assert(pairDisplay.kickerRank == static_cast<int>(CARDNUM::ACE));

    const HandTypeDisplayData fullHouseDisplay = HandType<CARDNUM>{
        FULL_HOUSE, {CARDNUM::KING, CARDNUM::NUM_7}
    }.displayData();
    assert(fullHouseDisplay.definingRanks.size() == 2);
    assert(!fullHouseDisplay.hasKicker());

    const HandTypeDisplayData royalFlushDisplay = HandType<CARDNUM>{
        STRAIGHT_FLUSH, {CARDNUM::ACE}
    }.displayData();
    assert(royalFlushDisplay.royalFlush);

    Position position(2, 1);
    Game<CARDNUM> game(position, 200, HumanPlayer<CARDNUM>("Human", 200), 0);

    const TableSnapshot initial = game.snapshot();
    assert(initial.players.size() == 2);
    assert(initial.publicCards.size() == 5);
    assert(initial.players[0].human);
    assert(initial.players[0].cards[0].visible);
    assert(initial.players[0].handType.has_value());
    assert(!initial.players[0].handType->definingRanks.empty());
    assert(!initial.players[1].cards[0].visible);
    assert(initial.players[1].cards[0].rank == -1);
    assert(!initial.players[1].handType.has_value());

    const DecisionRequest firstDecision = game.decisionRequest();
    assert(firstDecision.playerIndex == 0);
    assert(firstDecision.human);
    assert(firstDecision.maxRaise == initial.players[0].chips);

    bool rejectedInvalidRaise = false;
    try {
        game.submitAction({RAISE, firstDecision.chipsToCall});
    } catch (const Error&) {
        rejectedInvalidRaise = true;
    }
    assert(rejectedInvalidRaise);

    while (!game.isEnd()) {
        const DecisionRequest decision = game.decisionRequest();
        assert(decision.playerIndex >= 0);
        game.submitAction({CALL, 0});
    }

    const TableSnapshot showdown = game.snapshot();
    assert(showdown.roundEnded);
    assert(showdown.players[1].cards[0].visible);
    assert(showdown.players[1].handType.has_value());

    const RoundResult firstSettlement = game.settleRound();
    const TableSnapshot settled = game.snapshot();
    const RoundResult secondSettlement = game.settleRound();
    const TableSnapshot settledAgain = game.snapshot();
    assert(firstSettlement.settled);
    assert(secondSettlement.settled);
    assert(settled.roundSettled);
    assert(settled.players[0].chips == settledAgain.players[0].chips);
    assert(settled.players[1].chips == settledAgain.players[1].chips);

    game.nextRound();
    const TableSnapshot nextRound = game.snapshot();
    assert(!nextRound.roundEnded);
    assert(!nextRound.roundSettled);
    assert(!nextRound.players[1].cards[0].visible);

    Game<CARDNUM> foldedGame(
        position, 200, HumanPlayer<CARDNUM>("Human", 200), 0);
    foldedGame.submitAction({FOLD, 0});
    const TableSnapshot foldedShowdown = foldedGame.snapshot();
    assert(foldedShowdown.roundEnded);
    assert(foldedShowdown.players[0].folded);
    // 弃牌者仍能看到自己的底牌；无人跟注时最后赢家不亮牌。
    assert(foldedShowdown.players[0].cards[0].visible);
    assert(foldedShowdown.players[0].handType.has_value());
    assert(!foldedShowdown.players[1].cards[0].visible);
    assert(!foldedShowdown.players[1].handType.has_value());

    // 完整加注至少为“跟注额 + 上一次完整加注幅度”。
    {
        TableRules rules;
        rules.initialChips = 200;
        std::vector<SeatSpec> seats = {
            {"A", 200, SeatKind::RemoteHuman},
            {"B", 200, SeatKind::RemoteHuman},
            {"C", 200, SeatKind::RemoteHuman},
        };
        Game<CARDNUM> minRaiseGame(rules, seats, 0, 0x51A7ULL, -1);
        const DecisionRequest request = minRaiseGame.decisionRequest();
        const int seat = request.playerIndex;
        assert(request.chipsToCall == 2);
        assert(request.minRaise == 4);
        bool rejected = false;
        try {
            minRaiseGame.submitActionForSeat(seat, {RAISE, 3});
        } catch (const Error&) {
            rejected = true;
        }
        assert(rejected);
        minRaiseGame.submitActionForSeat(seat, {RAISE, 4});
    }

    // 不足完整幅度的 all-in 提高跟注额，但不重新开放已行动玩家的加注权。
    {
        TableRules rules;
        rules.initialChips = 100;
        std::vector<SeatSpec> seats = {
            {"A", 100, SeatKind::RemoteHuman},
            {"B", 100, SeatKind::RemoteHuman},
            {"C", 11, SeatKind::RemoteHuman},
        };
        Game<CARDNUM> shortAllIn(rules, seats, 0, 0x51A8ULL, -1);
        assert(shortAllIn.decisionRequest().playerIndex == 0);
        shortAllIn.submitActionForSeat(0, {RAISE, 10});
        shortAllIn.submitActionForSeat(1, {CALL, 0});
        assert(shortAllIn.decisionRequest().playerIndex == 2);
        shortAllIn.submitActionForSeat(2, {RAISE, 9});
        const DecisionRequest afterShort = shortAllIn.decisionRequest();
        assert(afterShort.playerIndex == 0);
        assert(afterShort.chipsToCall == 1);
        assert(std::find(afterShort.legalActions.begin(),
                         afterShort.legalActions.end(), RAISE)
               == afterShort.legalActions.end());
    }

    Position botFirstPosition(2, 1);
    Game<CARDNUM> botFirstGame(
        botFirstPosition, 200, HumanPlayer<CARDNUM>("Human", 200), 1);
    assert(!botFirstGame.isHumanTurn());
    const int botIndex = botFirstGame.decisionRequest().playerIndex;
    botFirstGame.advanceBot();
    const TableSnapshot afterBot = botFirstGame.snapshot();
    assert(afterBot.players[botIndex].hasLastAction);
    assert(afterBot.players[botIndex].lastAction.id == botIndex);
    return 0;
}
