// 共享翻后分析模块（holdemPostflop）单元测试：
// 牌面纹理、听牌 outs 计数、"已成顺/同花不算听牌"回归、街阶边界与短牌实例化。
#include "card.h"
#include "handType.h"
#include "holdemPostflop.h"

#include <cassert>
#include <vector>

namespace {

using namespace holdem;

Card<CARDNUM> c(CARDNUM rank, SUIT suit) {
    return Card<CARDNUM>(rank, suit);
}

std::vector<Card<CARDNUM>> hand(Card<CARDNUM> a, Card<CARDNUM> b) {
    return std::vector<Card<CARDNUM>>{a, b};
}

std::vector<Card<CARDNUM>> board(Card<CARDNUM> a, Card<CARDNUM> b,
                                 Card<CARDNUM> d) {
    return std::vector<Card<CARDNUM>>{a, b, d};
}

} // namespace

int main() {
    // ---- 牌面纹理 ----
    {
        // 干面：K♥7♦2♣（无连张、无两同花、有高牌）
        assert(postflop::computeBoardTexture({{11, 2}, {5, 1}, {0, 0}}, 0, 13)
               == postflop::kTextureDry);

        // 双色动态面：A♥K♥7♦（两同花）
        assert(postflop::computeBoardTexture({{12, 2}, {11, 2}, {5, 1}}, 0, 13)
               == postflop::kTextureDynamic);

        // 低位连张面：5♥6♦7♣8♠2♥（连张且无 T+ 高牌）
        assert(postflop::computeBoardTexture(
                   {{3, 2}, {4, 1}, {5, 0}, {6, 3}, {0, 2}}, 0, 13)
               == postflop::kTextureLowConnected);

        // 三同花面：A♥K♥Q♥5♦2♣（连张 + 高牌 → 动态）
        assert(postflop::computeBoardTexture(
                   {{12, 2}, {11, 2}, {10, 2}, {3, 1}, {0, 0}}, 0, 13)
               == postflop::kTextureDynamic);

        // 轮子连张：A♥2♦3♣（首秩为 0 时检查 A-2-3-4-5 窗口）
        assert(postflop::computeBoardTexture({{12, 2}, {0, 1}, {1, 0}}, 0, 13)
               == postflop::kTextureDynamic);
    }

    // ---- 同花听牌：9 outs ----
    {
        // A♥K♥ 在 Q♥7♥2♣：手牌+牌面红桃共 4 张，剩余 9 张红桃全部成同花。
        const auto f = postflop::analyzeBoard<CARDNUM>(
            hand(c(CARDNUM::ACE, SUIT::HEA), c(CARDNUM::KING, SUIT::HEA)),
            board(c(CARDNUM::QUEEN, SUIT::HEA), c(CARDNUM::NUM_7, SUIT::HEA),
                  c(CARDNUM::NUM_2, SUIT::CLU)),
            1);
        assert(f.madeRank == static_cast<int>(HIGH_CARD));
        assert(f.hasFlushDraw);
        assert(!f.hasStraightDraw);
        assert(f.outs == 9);
        assert(f.strongDraw); // 翻牌阈值：outs >= 8
    }

    // ---- 两头顺听牌：8 outs ----
    {
        // 6♠7♥ 在 8♦9♣2♠：5 与 10 各 4 张成顺。
        const auto f = postflop::analyzeBoard<CARDNUM>(
            hand(c(CARDNUM::NUM_6, SUIT::SPA), c(CARDNUM::NUM_7, SUIT::HEA)),
            board(c(CARDNUM::NUM_8, SUIT::DIA), c(CARDNUM::NUM_9, SUIT::CLU),
                  c(CARDNUM::NUM_2, SUIT::SPA)),
            1);
        assert(f.madeRank == static_cast<int>(HIGH_CARD));
        assert(f.hasStraightDraw);
        assert(!f.hasFlushDraw);
        assert(f.outs == 8);
        assert(f.strongDraw);
    }

    // ---- 卡顺听牌：4 outs，翻牌不算强听牌 ----
    {
        // 5♠6♥ 在 8♦9♣2♠：只有 7 成 5-6-7-8-9。
        const auto f = postflop::analyzeBoard<CARDNUM>(
            hand(c(CARDNUM::NUM_5, SUIT::SPA), c(CARDNUM::NUM_6, SUIT::HEA)),
            board(c(CARDNUM::NUM_8, SUIT::DIA), c(CARDNUM::NUM_9, SUIT::CLU),
                  c(CARDNUM::NUM_2, SUIT::SPA)),
            1);
        assert(f.hasStraightDraw);
        assert(f.outs == 4);
        assert(!f.strongDraw); // 4 < 8
    }

    // ---- 组合听牌（同花 + 顺子）：outs 为去重并集 ----
    {
        // A♠K♠ 在 Q♠J♠2♥：黑桃听牌 9 张（含 T♠ 同花顺）+ 非黑桃 T 3 张 = 12。
        const auto f = postflop::analyzeBoard<CARDNUM>(
            hand(c(CARDNUM::ACE, SUIT::SPA), c(CARDNUM::KING, SUIT::SPA)),
            board(c(CARDNUM::QUEEN, SUIT::SPA), c(CARDNUM::JACK, SUIT::SPA),
                  c(CARDNUM::NUM_2, SUIT::HEA)),
            1);
        assert(f.hasFlushDraw);
        assert(f.hasStraightDraw);
        assert(f.outs == 12);
        assert(f.outs <= 45); // 不超过剩余未见牌数
    }

    // ---- 回归：已成顺子不得计为听牌 ----
    {
        // 6♠7♥ 在 8♦9♣T♠：6-7-8-9-T 已是顺子。
        const auto f = postflop::analyzeBoard<CARDNUM>(
            hand(c(CARDNUM::NUM_6, SUIT::SPA), c(CARDNUM::NUM_7, SUIT::HEA)),
            board(c(CARDNUM::NUM_8, SUIT::DIA), c(CARDNUM::NUM_9, SUIT::CLU),
                  c(CARDNUM::NUM_10, SUIT::SPA)),
            1);
        assert(f.madeRank == static_cast<int>(STRAIGHT));
        assert(f.outs == 0);
        assert(!f.strongDraw);
        assert(!f.hasStraightDraw);
        assert(!f.hasFlushDraw);
    }

    // ---- 回归：已成同花不得计为听牌 ----
    {
        // A♠K♠ 在 Q♠J♠2♠：5 张黑桃已是同花。
        const auto f = postflop::analyzeBoard<CARDNUM>(
            hand(c(CARDNUM::ACE, SUIT::SPA), c(CARDNUM::KING, SUIT::SPA)),
            board(c(CARDNUM::QUEEN, SUIT::SPA), c(CARDNUM::JACK, SUIT::SPA),
                  c(CARDNUM::NUM_2, SUIT::SPA)),
            1);
        assert(f.madeRank == static_cast<int>(FLUSH));
        assert(f.outs == 0);
        assert(!f.strongDraw);
    }

    // ---- 河牌边界：outs 恒为 0 ----
    {
        const auto f = postflop::analyzeBoard<CARDNUM>(
            hand(c(CARDNUM::ACE, SUIT::HEA), c(CARDNUM::KING, SUIT::HEA)),
            board(c(CARDNUM::QUEEN, SUIT::HEA), c(CARDNUM::NUM_7, SUIT::HEA),
                  c(CARDNUM::NUM_2, SUIT::CLU)),
            3);
        assert(f.outs == 0);
        assert(!f.strongDraw);
        assert(!f.hasFlushDraw); // 河牌不再计算听牌标志
    }

    // ---- 转牌阈值：outs >= 6 为强听牌 ----
    {
        // 同花听牌 9 outs >= 6 → 强。
        const auto flushDraw = postflop::analyzeBoard<CARDNUM>(
            hand(c(CARDNUM::ACE, SUIT::HEA), c(CARDNUM::KING, SUIT::HEA)),
            board(c(CARDNUM::QUEEN, SUIT::HEA), c(CARDNUM::NUM_7, SUIT::HEA),
                  c(CARDNUM::NUM_2, SUIT::CLU)),
            2);
        assert(flushDraw.outs == 9);
        assert(flushDraw.strongDraw);

        // 卡顺 4 outs < 6 → 不强。
        const auto gutshot = postflop::analyzeBoard<CARDNUM>(
            hand(c(CARDNUM::NUM_5, SUIT::SPA), c(CARDNUM::NUM_6, SUIT::HEA)),
            board(c(CARDNUM::NUM_8, SUIT::DIA), c(CARDNUM::NUM_9, SUIT::CLU),
                  c(CARDNUM::NUM_2, SUIT::SPA)),
            2);
        assert(gutshot.outs == 4);
        assert(!gutshot.strongDraw);
    }

    // ---- 一对但无提升路径：outs = 0 ----
    {
        // A♠A♥ 在 K♦7♣2♠：只有对子，无顺/同花可能。
        const auto f = postflop::analyzeBoard<CARDNUM>(
            hand(c(CARDNUM::ACE, SUIT::SPA), c(CARDNUM::ACE, SUIT::HEA)),
            board(c(CARDNUM::KING, SUIT::DIA), c(CARDNUM::NUM_7, SUIT::CLU),
                  c(CARDNUM::NUM_2, SUIT::SPA)),
            1);
        assert(f.madeRank == static_cast<int>(ONE_PAIR));
        assert(f.outs == 0);
    }

    // ---- 短牌实例化：编译通过且听牌计数正确 ----
    {
        // Q♠J♥ 在 K♦A♣7♠：只有 T 成 9-T-J-Q-K（4 outs）。
        // 注意避开 A-6-7-8-9：HandType<SHORT_CARDNUM> 将其视为低顺。
        using SCard = Card<SHORT_CARDNUM>;
        const auto f = postflop::analyzeBoard<SHORT_CARDNUM>(
            std::vector<SCard>{SCard(SHORT_CARDNUM::QUEEN, SUIT::SPA),
                               SCard(SHORT_CARDNUM::JACK, SUIT::HEA)},
            std::vector<SCard>{SCard(SHORT_CARDNUM::KING, SUIT::DIA),
                               SCard(SHORT_CARDNUM::ACE, SUIT::CLU),
                               SCard(SHORT_CARDNUM::NUM_7, SUIT::SPA)},
            1);
        assert(f.madeRank == static_cast<int>(HIGH_CARD));
        assert(f.hasStraightDraw);
        assert(f.outs == 4);
    }
    {
        // 短牌已成顺：6♠7♥ 在 8♦9♥T♠。
        using SCard = Card<SHORT_CARDNUM>;
        const auto f = postflop::analyzeBoard<SHORT_CARDNUM>(
            std::vector<SCard>{SCard(SHORT_CARDNUM::NUM_6, SUIT::SPA),
                               SCard(SHORT_CARDNUM::NUM_7, SUIT::HEA)},
            std::vector<SCard>{SCard(SHORT_CARDNUM::NUM_8, SUIT::DIA),
                               SCard(SHORT_CARDNUM::NUM_9, SUIT::HEA),
                               SCard(SHORT_CARDNUM::NUM_10, SUIT::SPA)},
            1);
        assert(f.madeRank == static_cast<int>(STRAIGHT));
        assert(f.outs == 0);
        assert(!f.strongDraw);
    }

    return 0;
}
