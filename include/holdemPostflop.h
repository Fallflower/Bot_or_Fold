#ifndef HOLDEM_HOLDEM_POSTFLOP_H
#define HOLDEM_HOLDEM_POSTFLOP_H

#include "card.h"
#include "handType.h"
#include <algorithm>
#include <vector>

// 共享翻后牌面分析：纹理、成牌等级、听牌 outs。
// BotPlayer 与范围模型（RangeModel）共用，避免两处各自实现导致口径漂移。
namespace holdem {
namespace postflop {

enum BoardTexture {
    kTextureDry = 0,
    kTextureDynamic = 1,
    kTextureLowConnected = 2,
};

struct BoardFeatures {
    int texture = kTextureDry;
    int madeRank = static_cast<int>(HIGH_CARD); // hole+board 最佳牌型（HANDRANK）
    int outs = 0;                               // 能提升到顺子及以上的未见牌张数
    bool hasFlushDraw = false;
    bool hasStraightDraw = false;
    bool strongDraw = false;
};

// 轻量组合强度分类的桶（范围加权用）。
enum ComboBucket {
    kBucketAir = 0,        // 高牌/空气
    kBucketMediumPair,     // 非顶对的一对
    kBucketDraw,           // 听牌（同花/顺子听牌，未成顺以上）
    kBucketStrong,         // 两对+ 或 顶对/超对
};

struct ComboStrength {
    int madeRank = static_cast<int>(HIGH_CARD);
    bool hasFlushDraw = false;
    bool hasStraightDraw = false;
    bool topPairOrBetter = false; // 一对且对子秩 >= 牌面最高秩（顶对/超对）
    int bucket = kBucketAir;
};

// 牌面纹理（仅依赖公共牌）。board 至少 3 张时才有意义。
// boardRanksSuits: (rank, suit) 对；firstRank/rankCount 区分标准牌与短牌。
inline int computeBoardTexture(const std::vector<std::pair<int, int>>& boardRanksSuits,
                               int firstRank, int rankCount) {
    bool boardRank[13] = {};
    int boardSuit[4] = {};
    bool highBoard = false;
    for (const auto& rs : boardRanksSuits) {
        const int rank = rs.first;
        const int suit = rs.second;
        if (rank >= 0 && rank < 13) boardRank[rank] = true;
        if (rank >= 8) highBoard = true; // T 及以上
        if (suit >= 0 && suit < 4) ++boardSuit[suit];
    }
    int maxBoardSuit = 0;
    for (int s = 0; s < 4; ++s) maxBoardSuit = std::max(maxBoardSuit, boardSuit[s]);

    bool connected = false;
    const auto windowHasThree = [&](const int* ranks) {
        int have = 0;
        for (int i = 0; i < 5; ++i)
            if (boardRank[ranks[i]]) ++have;
        return have >= 3;
    };
    for (int start = firstRank; start <= firstRank + rankCount - 5 && !connected; ++start) {
        int ranks[5] = {start, start + 1, start + 2, start + 3, start + 4};
        if (windowHasThree(ranks)) connected = true;
    }
    // A-2-3-4-5 轮子（仅标准牌，首秩为 0 时）。
    if (!connected && firstRank == 0) {
        const int wheel[5] = {12, 0, 1, 2, 3};
        if (windowHasThree(wheel)) connected = true;
    }

    if (connected && !highBoard) return kTextureLowConnected;
    if (connected || maxBoardSuit >= 2) return kTextureDynamic;
    return kTextureDry;
}

// 完整分析英雄手牌：纹理 + 成牌 + 听牌 outs（枚举未见牌）。
// 仅 street 1/2（翻牌/转牌）且未成顺子以上时计算听牌；河牌 outs=0。
// 修正旧实现把“已成顺/同花”误判为听牌的问题：madeRank >= STRAIGHT 时不再计 outs。
template<typename NumT>
BoardFeatures analyzeBoard(const std::vector<Card<NumT>>& holeCards,
                           const std::vector<Card<NumT>>& board,
                           int street) {
    BoardFeatures f;
    constexpr int firstRank = kFirstRank<NumT>;
    constexpr int rankCount = kRankCount<NumT>;

    std::vector<Card<NumT>> all = holeCards;
    all.insert(all.end(), board.begin(), board.end());
    f.madeRank = static_cast<int>(HandType<NumT>::evaluate(all).rank);

    if (static_cast<int>(board.size()) >= 3) {
        std::vector<std::pair<int, int>> rs;
        rs.reserve(board.size());
        for (const auto& c : board)
            rs.emplace_back(static_cast<int>(c.getNum()), static_cast<int>(c.getSuit()));
        f.texture = computeBoardTexture(rs, firstRank, rankCount);
    }

    if (street >= 1 && street <= 2 && f.madeRank < STRAIGHT) {
        bool used[52] = {};
        for (const auto& c : holeCards) {
            const int id = static_cast<int>(c.getNum()) * 4 + static_cast<int>(c.getSuit());
            if (id >= 0 && id < 52) used[id] = true;
        }
        for (const auto& c : board) {
            const int id = static_cast<int>(c.getNum()) * 4 + static_cast<int>(c.getSuit());
            if (id >= 0 && id < 52) used[id] = true;
        }

        // 同花听牌：手牌至少 1 张某花色，且手牌+牌面该花色共 4 张。
        int holeSuit[4] = {};
        int boardSuit[4] = {};
        for (const auto& c : holeCards) {
            const int s = static_cast<int>(c.getSuit());
            if (s >= 0 && s < 4) ++holeSuit[s];
        }
        for (const auto& c : board) {
            const int s = static_cast<int>(c.getSuit());
            if (s >= 0 && s < 4) ++boardSuit[s];
        }
        for (int s = 0; s < 4; ++s) {
            if (holeSuit[s] >= 1 && boardSuit[s] >= 1
                && holeSuit[s] + boardSuit[s] == 4) {
                f.hasFlushDraw = true;
                break;
            }
        }

        // 枚举未见牌：能提升到顺子及以上的计为 outs。
        int outs = 0;
        std::vector<Card<NumT>> evalCards = all;
        for (int r = firstRank; r < firstRank + rankCount; ++r) {
            for (int s = 0; s < 4; ++s) {
                const int id = r * 4 + s;
                if (used[id]) continue;
                evalCards.emplace_back(static_cast<NumT>(r), static_cast<SUIT>(s));
                const int newRank =
                    static_cast<int>(HandType<NumT>::evaluate(evalCards).rank);
                evalCards.pop_back();
                if (newRank > f.madeRank && newRank >= STRAIGHT) {
                    ++outs;
                    if (newRank == STRAIGHT || newRank == STRAIGHT_FLUSH)
                        f.hasStraightDraw = true;
                }
            }
        }
        f.outs = std::min(outs, 15);
        f.strongDraw = f.outs >= (street == 1 ? 8 : 6);
    }

    return f;
}

// 轻量组合强度分类（范围加权用）：不做未见牌枚举，O(7) 秩/花色计数。
// holeA/holeB 为牌 id（rank*4+suit, 0..51）；boardRanks/boardSuits 为牌面秩/花色数组。
// boardHighRank 为牌面最高秩（用于顶对判断）；wheelAllowed 是否允许 A-2-3-4-5 顺子。
ComboStrength classifyCombo(int holeA, int holeB,
                            const int* boardRanks, const int* boardSuits, int boardCount,
                            int boardHighRank, bool wheelAllowed);

} // namespace postflop
} // namespace holdem

#endif