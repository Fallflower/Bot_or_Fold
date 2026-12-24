#include "holdemPostflop.h"

namespace holdem {
namespace postflop {

namespace {

// 轻量 7 张牌型类别判断（只关心 HANDRANK 类别，不比较踢脚）。
// ranks/suits 为合并后的 hole+board 数组（n <= 7）。
// 用于范围加权，避免调用完整的 HandType::evaluate（C(7,5) 组合）。
int quickHandRank(const int* ranks, const int* suits, int n, bool wheelAllowed) {
    int suitCount[4] = {};
    for (int i = 0; i < n; ++i) {
        if (suits[i] >= 0 && suits[i] < 4) ++suitCount[suits[i]];
    }
    bool flush = false;
    for (int s = 0; s < 4; ++s)
        if (suitCount[s] >= 5) flush = true;

    bool present[13] = {};
    for (int i = 0; i < n; ++i) {
        if (ranks[i] >= 0 && ranks[i] < 13) present[ranks[i]] = true;
    }
    bool straight = false;
    // 标准牌：秩 0..12（2..A）；短牌：秩 4..12（6..A）。
    const int first = wheelAllowed ? 0 : 4;
    const int last = wheelAllowed ? 12 : 12;
    for (int start = first; start + 4 <= last; ++start) {
        if (present[start] && present[start + 1] && present[start + 2]
            && present[start + 3] && present[start + 4]) {
            straight = true;
            break;
        }
    }
    if (!straight && wheelAllowed) {
        // A-2-3-4-5 轮子。
        if (present[12] && present[0] && present[1] && present[2] && present[3])
            straight = true;
    }

    int multiplicity[13] = {};
    for (int i = 0; i < n; ++i) {
        if (ranks[i] >= 0 && ranks[i] < 13) ++multiplicity[ranks[i]];
    }
    int pairs = 0, trips = 0, quads = 0;
    for (int r = 0; r < 13; ++r) {
        if (multiplicity[r] == 2) ++pairs;
        else if (multiplicity[r] == 3) ++trips;
        else if (multiplicity[r] >= 4) ++quads;
    }

    if (straight && flush) return STRAIGHT_FLUSH;
    if (quads) return FOUR_OF_A_KIND;
    if (trips && pairs >= 1) return FULL_HOUSE;
    if (flush) return FLUSH;
    if (straight) return STRAIGHT;
    if (trips) return THREE_OF_A_KIND;
    if (pairs >= 2) return TWO_PAIR;
    if (pairs == 1) return ONE_PAIR;
    return HIGH_CARD;
}

} // namespace

ComboStrength classifyCombo(int holeA, int holeB,
                            const int* boardRanks, const int* boardSuits, int boardCount,
                            int boardHighRank, bool wheelAllowed) {
    ComboStrength cs;
    if (boardCount <= 0) return cs;

    const int rankA = holeA / 4, suitA = holeA % 4;
    const int rankB = holeB / 4, suitB = holeB % 4;

    int ranks[7];
    int suits[7];
    int n = 0;
    ranks[n] = rankA; suits[n] = suitA; ++n;
    ranks[n] = rankB; suits[n] = suitB; ++n;
    for (int i = 0; i < boardCount && n < 7; ++i) {
        ranks[n] = boardRanks[i];
        suits[n] = boardSuits[i];
        ++n;
    }

    cs.madeRank = quickHandRank(ranks, suits, n, wheelAllowed);

    // 顶对/超对判断：一对且对子秩 >= 牌面最高秩。
    if (cs.madeRank == ONE_PAIR) {
        int multiplicity[13] = {};
        for (int i = 0; i < n; ++i) {
            if (ranks[i] >= 0 && ranks[i] < 13) ++multiplicity[ranks[i]];
        }
        for (int r = 0; r < 13; ++r) {
            if (multiplicity[r] == 2) {
                cs.topPairOrBetter = (boardHighRank >= 0) ? (r >= boardHighRank) : true;
                break;
            }
        }
    } else if (cs.madeRank >= TWO_PAIR) {
        cs.topPairOrBetter = true;
    }

    // 同花听牌：手牌至少 1 张某花色，且手牌+牌面该花色共 4 张。
    int holeSuit[4] = {};
    int totalSuit[4] = {};
    if (suitA >= 0 && suitA < 4) { ++holeSuit[suitA]; ++totalSuit[suitA]; }
    if (suitB >= 0 && suitB < 4) { ++holeSuit[suitB]; ++totalSuit[suitB]; }
    for (int i = 0; i < boardCount; ++i) {
        const int s = boardSuits[i];
        if (s >= 0 && s < 4) ++totalSuit[s];
    }
    for (int s = 0; s < 4; ++s) {
        if (holeSuit[s] >= 1 && totalSuit[s] == 4) {
            cs.hasFlushDraw = true;
            break;
        }
    }

    // 顺子听牌：未成顺以上时，存在某个 5 连秩窗口恰有 4 张在场。
    if (cs.madeRank < STRAIGHT) {
        bool present[13] = {};
        for (int i = 0; i < n; ++i) {
            if (ranks[i] >= 0 && ranks[i] < 13) present[ranks[i]] = true;
        }
        const int first = wheelAllowed ? 0 : 4;
        for (int start = first; start + 4 <= 12 && !cs.hasStraightDraw; ++start) {
            int have = 0;
            for (int k = 0; k < 5; ++k)
                if (present[start + k]) ++have;
            if (have == 4) cs.hasStraightDraw = true;
        }
        if (!cs.hasStraightDraw && wheelAllowed) {
            // 轮子听牌：A-2-3-4-5 窗口缺一张。
            int have = 0;
            const int wheel[5] = {12, 0, 1, 2, 3};
            for (int k = 0; k < 5; ++k)
                if (present[wheel[k]]) ++have;
            if (have == 4) cs.hasStraightDraw = true;
        }
    }

    // 分桶：强成牌 > 听牌 > 中对 > 空气。
    if (cs.madeRank >= TWO_PAIR || cs.topPairOrBetter) {
        cs.bucket = kBucketStrong;
    } else if (cs.hasFlushDraw || cs.hasStraightDraw) {
        cs.bucket = kBucketDraw;
    } else if (cs.madeRank == ONE_PAIR) {
        cs.bucket = kBucketMediumPair;
    } else {
        cs.bucket = kBucketAir;
    }

    return cs;
}

} // namespace postflop
} // namespace holdem