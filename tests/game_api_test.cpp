#include "game.h"
#include "assistant.h"
#include "deck.h"
#include <algorithm>
#include <cassert>
#include <stdexcept>
#include <type_traits>

static_assert(!std::is_default_constructible_v<Game<CARDNUM>>);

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
    // 单挑时 dealer 座位是 SB，另一位是 BB；快照标签必须与 find()
    // 及实际行动顺序一致。
    assert(initial.players[0].position == " B B ");
    assert(initial.players[1].position == " S B ");
    assert(initial.publicCards.size() == 5);
    assert(initial.players[0].human);
    assert(initial.players[0].cards[0].visible);
    assert(initial.players[0].handType.has_value());
    assert(!initial.players[0].handType->definingRanks.empty());
    assert(!initial.players[1].cards[0].visible);
    assert(initial.players[1].cards[0].rank == -1);
    assert(!initial.players[1].handType.has_value());

    const DecisionRequest firstDecision = game.decisionRequest();
    // 单挑时 dealer 兼小盲，preflop 由 dealer（此处座位 1）先行动。
    assert(firstDecision.playerIndex == 1);
    assert(!firstDecision.human);
    assert(firstDecision.maxRaise
           == initial.players[firstDecision.playerIndex].chips);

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
        position, 200, HumanPlayer<CARDNUM>("Human", 200), 1);
    // 单挑时 dealer/SB 是人类；翻前面对大盲直接弃牌。
    foldedGame.submitAction({FOLD, 0});
    const TableSnapshot foldedShowdown = foldedGame.snapshot();
    assert(foldedShowdown.roundEnded);
    assert(foldedShowdown.players[1].folded);
    // 弃牌者仍能看到自己的底牌；无人跟注时最后赢家不亮牌。
    assert(foldedShowdown.players[1].cards[0].visible);
    assert(foldedShowdown.players[1].handType.has_value());
    assert(!foldedShowdown.players[0].cards[0].visible);
    assert(!foldedShowdown.players[0].handType.has_value());

    // 盲注按实际筹码扣除；耗尽筹码的盲注立即 all-in，不再等待行动。
    {
        TableRules rules;
        rules.initialChips = 200;
        std::vector<SeatSpec> seats = {
            {"A", 200, SeatKind::RemoteHuman},
            {"B", 200, SeatKind::RemoteHuman},
            {"C", 2, SeatKind::RemoteHuman},
        };
        Game<CARDNUM> blindAllIn(rules, seats, 0, 0x51B1ULL, -1);
        const TableSnapshot view = blindAllIn.snapshot();
        assert(view.players[2].allIn);
        assert(view.players[2].chips == 0);
        assert(blindAllIn.activeSeat() != 2);
        blindAllIn.submitActionForSeat(blindAllIn.activeSeat(), {RAISE, 4});
        blindAllIn.submitActionForSeat(blindAllIn.activeSeat(), {CALL, 0});
        assert(blindAllIn.activeSeat() != 2);
        assert(!blindAllIn.snapshotForSeat(2).awaitingHumanAction);
    }
    {
        TableRules rules;
        rules.initialChips = 2;
        std::vector<SeatSpec> seats = {
            {"A", 1, SeatKind::RemoteHuman},
            {"B", 1, SeatKind::RemoteHuman},
        };
        Game<CARDNUM> allInGame(rules, seats, 0, 0x51B2ULL, -1);
        assert(allInGame.isEnd());
    }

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

    // 超过牌堆容量的座位数必须在发牌前被拒绝。
    {
        TableRules rules;
        rules.initialChips = 200;
        std::vector<SeatSpec> standardSeats;
        for (int i = 0; i < 24; ++i) {
            standardSeats.push_back(
                {"P" + std::to_string(i), 200, SeatKind::RemoteHuman});
        }
        bool rejected = false;
        try {
            Game<CARDNUM> tooMany(rules, standardSeats, 0, 0x51B3ULL, -1);
        } catch (const Error&) {
            rejected = true;
        }
        assert(rejected);

        std::vector<SeatSpec> shortSeats;
        for (int i = 0; i < 16; ++i) {
            shortSeats.push_back(
                {"S" + std::to_string(i), 200, SeatKind::RemoteHuman});
        }
        rejected = false;
        try {
            Game<SHORT_CARDNUM> tooManyShort(
                rules, shortSeats, 0, 0x51B4ULL, -1);
        } catch (const Error&) {
            rejected = true;
        }
        assert(rejected);

        Deck<SHORT_CARDNUM> deck;
        std::vector<std::vector<Card<SHORT_CARDNUM>>> hands;
        rejected = false;
        try {
            deck.deal(16, hands);
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        assert(rejected);
    }

    // 上一街最后行动者（例如 BB 收街 check）在下一条街仍应保留
    // 加注权；不能因为 checkState() 重置后又清一次而变成只能 CALL。
    {
        TableRules rules;
        rules.initialChips = 200;
        std::vector<SeatSpec> seats = {
            {"A", 200, SeatKind::RemoteHuman},
            {"B", 200, SeatKind::RemoteHuman},
            {"C", 200, SeatKind::RemoteHuman},
        };
        Game<CARDNUM> raiseRightsGame(rules, seats, 0, 0x51B5ULL, -1);
        while (!raiseRightsGame.isEnd()
               && raiseRightsGame.snapshot().stateCode < 1) {
            const int seat = raiseRightsGame.snapshot().activePlayerIndex;
            raiseRightsGame.submitActionForSeat(seat, {CALL, 0});
        }
        assert(raiseRightsGame.snapshot().stateCode == 1);
        const int frontSeat =
            raiseRightsGame.snapshot().activePlayerIndex;
        raiseRightsGame.submitActionForSeat(frontSeat, {CALL, 0});
        const DecisionRequest heroDecision =
            raiseRightsGame.decisionRequest();
        assert(heroDecision.playerIndex != frontSeat);
        assert(std::find(heroDecision.legalActions.begin(),
                         heroDecision.legalActions.end(), RAISE)
               != heroDecision.legalActions.end());
        assert(heroDecision.minRaise > 0);
    }

    Position botFirstPosition(2, 1);
    Game<CARDNUM> botFirstGame(
        botFirstPosition, 200, HumanPlayer<CARDNUM>("Human", 200), 0);
    assert(!botFirstGame.isHumanTurn());
    const int botIndex = botFirstGame.decisionRequest().playerIndex;
    botFirstGame.advanceBot();
    const TableSnapshot afterBot = botFirstGame.snapshot();
    assert(afterBot.players[botIndex].hasLastAction);
    assert(afterBot.players[botIndex].lastAction.id == botIndex);
    return 0;
}
