#include "game.h"
#include "handType_.h"

#include <cassert>
#include <climits>
#include <initializer_list>
#include <vector>

namespace {

std::vector<Card<CARDNUM>> standardHand(std::initializer_list<CARDNUM> ranks,
                                       SUIT suit) {
    std::vector<Card<CARDNUM>> cards;
    for (CARDNUM rank : ranks) cards.emplace_back(rank, suit);
    return cards;
}

std::vector<Card<SHORT_CARDNUM>> shortHand(
    std::initializer_list<SHORT_CARDNUM> ranks, SUIT suit) {
    std::vector<Card<SHORT_CARDNUM>> cards;
    for (SHORT_CARDNUM rank : ranks) cards.emplace_back(rank, suit);
    return cards;
}

} // namespace

int main() {
    TableRules rules;
    rules.initialChips = 200;
    const std::vector<SeatSpec> seats = {
        {"P1", 200, SeatKind::RemoteHuman},
        {"P2", 200, SeatKind::RemoteHuman},
    };

    // 先构造标准牌局，再构造 Short Deck 牌局。旧实现会把两者共用的
    // 全局牌型表覆盖成最后加载的一份，导致先加载的模式查表失败。
    Game<CARDNUM> standard(rules, seats, 1, 0x11ULL, -1);
    Game<SHORT_CARDNUM> shortDeck(rules, seats, 1, 0x22ULL, -1);

    // 包含 2/3/4/5 的牌只存在于标准牌查表空间。
    const auto standardLow = advancedEvaluate<CARDNUM>(
        standardHand({CARDNUM::NUM_2, CARDNUM::NUM_3, CARDNUM::NUM_4,
                      CARDNUM::NUM_5, CARDNUM::NUM_7}, SUIT::CLU));
    const auto standardStraightFlush = advancedEvaluate<CARDNUM>(
        standardHand({CARDNUM::NUM_5, CARDNUM::NUM_6, CARDNUM::NUM_7,
                      CARDNUM::NUM_8, CARDNUM::NUM_9}, SUIT::HEA));
    assert(standardLow != INT_MAX);
    assert(standardStraightFlush != INT_MAX);
    assert(standardStraightFlush < standardLow);

    const auto shortLow = advancedEvaluate<SHORT_CARDNUM>(
        shortHand({SHORT_CARDNUM::NUM_6, SHORT_CARDNUM::NUM_8,
                   SHORT_CARDNUM::NUM_10, SHORT_CARDNUM::QUEEN,
                   SHORT_CARDNUM::ACE}, SUIT::CLU));
    const auto shortStraightFlush = advancedEvaluate<SHORT_CARDNUM>(
        shortHand({SHORT_CARDNUM::NUM_6, SHORT_CARDNUM::NUM_7,
                   SHORT_CARDNUM::NUM_8, SHORT_CARDNUM::NUM_9,
                   SHORT_CARDNUM::NUM_10}, SUIT::HEA));
    assert(shortLow != INT_MAX);
    assert(shortStraightFlush != INT_MAX);
    assert(shortStraightFlush < shortLow);

    // 两种模式在同进程内继续交错使用，结果仍应稳定。
    const auto standardAgain = advancedEvaluate<CARDNUM>(
        standardHand({CARDNUM::NUM_2, CARDNUM::NUM_3, CARDNUM::NUM_4,
                      CARDNUM::NUM_5, CARDNUM::NUM_7}, SUIT::CLU));
    assert(standardAgain == standardLow);

    return 0;
}
