#include "botPlayer.h"
#include "baselineRanges.h"
#include "gameLog.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <random>
#include <string>
#include <type_traits>
#include <vector>

namespace preflop = holdem::preflop;

namespace {

constexpr int kTextureDry = 0;
constexpr int kTextureDynamic = 1;
constexpr int kTextureLowConnected = 2;

int behindFromPosition(const std::string& position, int playerNum) {
    if (position == " B B ") return 0;
    if (position == " S B ") return 1;
    if (position == "  D  ") return 2;
    if (position == " C O ") return 3;
    if (position == " H J ") return 4;
    if (position == " M P ") return 5;
    if (position.find("UTG") != std::string::npos) {
        return std::max(6, playerNum > 1 ? playerNum - 1 : 6);
    }
    return 4;
}

// 从当前牌面提取听牌 outs 与牌面纹理（仅标准牌基线使用）。
template<typename NumT>
struct PostflopFeatures {
    int outs = 0;
    int texture = kTextureDry;
    bool strongDraw = false;
};

template<typename NumT>
PostflopFeatures<NumT> analyzePostflop(const gameInfo<NumT>& info) {
    PostflopFeatures<NumT> features;
    const int street = info.stateCode; // 1=flop, 2=turn, 3=river
    if (street <= 0 || street > 3) return features;

    bool present[13] = {};
    int holeSuit[4] = {};
    int boardSuit[4] = {};
    for (const auto& card : info.handCards) {
        const int rank = static_cast<int>(card.getNum());
        const int suit = static_cast<int>(card.getSuit());
        if (rank >= 0 && rank < 13) present[rank] = true;
        if (suit >= 0 && suit < 4) ++holeSuit[suit];
    }
    for (const auto& card : info.publicCards) {
        const int rank = static_cast<int>(card.getNum());
        const int suit = static_cast<int>(card.getSuit());
        if (rank >= 0 && rank < 13) present[rank] = true;
        if (suit >= 0 && suit < 4) ++boardSuit[suit];
    }

    int flushOuts = 0;
    int straightOuts = 0;
    if (street < 3) {
        for (int s = 0; s < 4; ++s) {
            if (holeSuit[s] >= 1 && boardSuit[s] >= 1
                && holeSuit[s] + boardSuit[s] == 4) {
                flushOuts = 9;
                break;
            }
        }
        bool missing[13] = {};
        int missingCount = 0;
        const auto checkWindow = [&](const int ranks[5]) {
            int have = 0;
            int miss = -1;
            for (int i = 0; i < 5; ++i) {
                if (present[ranks[i]]) {
                    ++have;
                } else {
                    miss = ranks[i];
                }
            }
            if (have == 4 && miss >= 0 && !missing[miss]) {
                missing[miss] = true;
                ++missingCount;
            }
        };
        for (int start = 0; start <= 8; ++start) {
            const int ranks[5] = {
                start, start + 1, start + 2, start + 3, start + 4};
            checkWindow(ranks);
        }
        const int wheel[5] = {12, 0, 1, 2, 3};
        checkWindow(wheel);
        if (missingCount == 1) straightOuts = 4;
        else if (missingCount >= 2) straightOuts = 8;
    }
    features.outs = std::min(15, flushOuts + straightOuts);
    features.strongDraw = street < 3
        && features.outs >= (street == 1 ? 8 : 6);

    // 牌面纹理：翻牌/转牌/河牌公共牌。
    if (info.publicCards.size() >= 3) {
        bool boardRank[13] = {};
        bool highBoard = false;
        for (const auto& card : info.publicCards) {
            const int rank = static_cast<int>(card.getNum());
            if (rank >= 0 && rank < 13) {
                boardRank[rank] = true;
                if (rank >= 8) highBoard = true; // T 及以上
            }
        }
        int maxBoardSuit = 0;
        for (int s = 0; s < 4; ++s) {
            maxBoardSuit = std::max(maxBoardSuit, boardSuit[s]);
        }
        bool connected = false;
        const auto windowHasThree = [&](const int ranks[5]) {
            int have = 0;
            for (int i = 0; i < 5; ++i) {
                if (boardRank[ranks[i]]) ++have;
            }
            return have >= 3;
        };
        for (int start = 0; start <= 8 && !connected; ++start) {
            const int ranks[5] = {
                start, start + 1, start + 2, start + 3, start + 4};
            if (windowHasThree(ranks)) connected = true;
        }
        const int wheel[5] = {12, 0, 1, 2, 3};
        if (!connected && windowHasThree(wheel)) connected = true;
        const bool twoTonePlus = maxBoardSuit >= 2;
        if (connected && !highBoard) {
            features.texture = kTextureLowConnected;
        } else if (connected || twoTonePlus) {
            features.texture = kTextureDynamic;
        } else {
            features.texture = kTextureDry;
        }
    }
    return features;
}

double valueBetThreshold(int street, int opponents) {
    // [street-1][opponents: 0=1人, 1=2人, 2=3人以上]
    static constexpr double kThresholds[3][3] = {
        {0.60, 0.48, 0.40}, // flop
        {0.63, 0.52, 0.45}, // turn
        {0.65, 0.55, 0.48}, // river
    };
    const int s = std::clamp(street, 1, 3) - 1;
    const int o = opponents <= 1 ? 0 : (opponents == 2 ? 1 : 2);
    return kThresholds[s][o];
}

double equityRealization(int street, bool inPosition, int opponents,
                         bool strongDraw, double spr,
                         bool facingAllInOrCommitted) {
    if (facingAllInOrCommitted) return 1.0;
    static constexpr double kIp[3] = {0.88, 0.95, 1.00};
    static constexpr double kOop[3] = {0.78, 0.88, 1.00};
    const int s = std::clamp(street, 1, 3) - 1;
    double value = inPosition ? kIp[s] : kOop[s];
    if (opponents > 1) value -= 0.03 * (opponents - 1);
    if (street < 3 && strongDraw && spr > 2.0) value += 0.05;
    return std::clamp(value, 0.5, 1.0);
}

} // namespace

template<typename NumT>
int BotPlayer<NumT>::pct() {
    std::uniform_int_distribution<int> dist(0, 99);
    return dist(*rng_);
}

// ---- Preflop hand scoring ----
template<typename NumT>
int BotPlayer<NumT>::calcPreflopScore(const gameInfo<NumT>& info) const {
    const auto& cards = info.handCards;
    if (cards.size() < 2) return 0;

    int r1 = static_cast<int>(cards[0].getNum());
    int r2 = static_cast<int>(cards[1].getNum());
    // r1 >= r2 according to deck::deal

    bool isPair = (r1 == r2);
    bool suited = (cards[0].getSuit() == cards[1].getSuit());
    // Chen Formula:
    // Step 1: Score highest card only
    double score;
    if (r1 == 12)      score = 10;     // A
    else if (r1 == 11) score = 8;      // K
    else if (r1 == 10) score = 7;      // Q
    else if (r1 == 9)  score = 6;      // J
    else               score = (r1 + 2) * 0.5;  // 10 to 2: half of card value

    // Step 2: Pairs — multiply by 2, minimum 5
    if (isPair) {
        score *= 2;
        if (score < 5) score = 5;
        return static_cast<int>(score + 0.5);
    }

    // Step 3: +2 if suited
    if (suited) score += 2;

    // Step 4 & 5: Gap penalty and Straight bonus
    int gap = r1 - r2 - 1;
    if (gap == 0)        score += 1;
    else if (gap == 2)   score -= 2;
    else if (gap == 3)   score -= 4;
    else if (gap >= 4)   score -= 5;

    // Step 6: Round half point scores up
    return static_cast<int>(score + 0.5);
}

template<typename NumT>
HandTier BotPlayer<NumT>::getTier(int score) const {
    if (score >= 13) return TIER_PREMIUM;   // AA, KK, QQ, AKs
    if (score >= 8)  return TIER_STRONG;    // above AJo
    if (score >= 5)  return TIER_PLAYABLE;  // above 43s, 53s, A2o, 
    if (score >= 3)  return TIER_MARGINAL;
    return TIER_TRASH;
}

/* ============================================================
 *                   Entry point
 * ============================================================
 * Fold/Call操作不用动betAmount
 * Raise操作需要设置betAmount为加注金额
*/
template<typename NumT>
ACTION BotPlayer<NumT>::makeAction(const gameInfo<NumT>& info, int &betAmount) {
    if (g_log) g_log->write(this->getName());
    if constexpr (std::is_same_v<NumT, CARDNUM>) {
        if (g_log) g_log->writeLine(" 进入标准牌基线策略");
        return standardAction(info, betAmount);
    }
    if (g_log) g_log->writeLine(" 进入短牌旧策略");
    bool mw = info.remainPlayerNum > 2;
    switch (info.stateCode) {
    case 0:
        if (g_log) g_log->writeLine(" 进入翻前决策");
        return actPreflop(info, betAmount, mw);
    case 1:
        if (g_log) g_log->writeLine(" 进入翻牌决策");
        return actFlop(info, betAmount, mw);
    case 2:
        if (g_log) g_log->writeLine(" 进入转牌决策");
        return actTurn(info, betAmount, mw);
    case 3:
        if (g_log) g_log->writeLine(" 进入河牌决策");
        return actRiver(info, betAmount, mw);
    default:
        return FOLD;
    }
}

// ============================================================
//            标准牌基线策略（Baseline Policy v1）
// ============================================================
template<typename NumT>
int BotPlayer<NumT>::depthBucket(const gameInfo<NumT>& info) const {
    const double bb = info.effectiveStackBB > 0.0
        ? info.effectiveStackBB : 100.0;
    return preflop::depthBucketFromEffectiveBB(bb);
}

template<typename NumT>
int BotPlayer<NumT>::playersBehind(const gameInfo<NumT>& info) const {
    if (!info.positionStr.empty()) {
        if (info.playersBehind > 0) return info.playersBehind;
        if (info.positionStr != " B B ") {
            return behindFromPosition(info.positionStr, info.playerNum);
        }
    }
    return info.playersBehind;
}

template<typename NumT>
int BotPlayer<NumT>::handClass(const gameInfo<NumT>& info) const {
    if (info.handCards.size() < 2) return -1;
    const auto& first = info.handCards[0];
    const auto& second = info.handCards[1];
    return preflop::handIndex(
        static_cast<int>(first.getNum()),
        static_cast<int>(second.getNum()),
        first.getSuit() == second.getSuit());
}

template<typename NumT>
ACTION BotPlayer<NumT>::legalize(const gameInfo<NumT>& info, ACTION action,
                                 int &betAmount) const {
    const auto can = [&](ACTION candidate) {
        return std::find(info.legalActions.begin(), info.legalActions.end(),
                         candidate) != info.legalActions.end();
    };
    if (action == RAISE) {
        if (!can(RAISE) || info.maxRaise <= 0
            || info.maxRaise <= info.chipsToCall) {
            betAmount = 0;
            return can(CALL) ? CALL : (can(FOLD) ? FOLD : CALL);
        }
        int minRaise = std::max(info.minRaise, info.chipsToCall + 1);
        if (minRaise > info.maxRaise) minRaise = info.maxRaise;
        betAmount = std::clamp(betAmount, minRaise, info.maxRaise);
        if (betAmount <= info.chipsToCall) {
            betAmount = 0;
            return can(CALL) ? CALL : (can(FOLD) ? FOLD : CALL);
        }
        return RAISE;
    }
    if (action == CALL) {
        betAmount = 0;
        if (can(CALL)) return CALL;
        return can(FOLD) ? FOLD : CALL;
    }
    if (action == FOLD) {
        betAmount = 0;
        if (can(FOLD)) return FOLD;
        return can(CALL) ? CALL : FOLD;
    }
    betAmount = 0;
    return can(CALL) ? CALL : (can(FOLD) ? FOLD : CALL);
}

template<typename NumT>
ACTION BotPlayer<NumT>::standardAction(const gameInfo<NumT>& info,
                                       int &betAmount) {
    betAmount = 0;
    if (info.stateCode > 3) return FOLD;
    const ACTION action = info.stateCode == 0
        ? standardPreflop(info, betAmount)
        : standardPostflop(info, betAmount);
    return legalize(info, action, betAmount);
}

template<typename NumT>
ACTION BotPlayer<NumT>::standardPreflop(const gameInfo<NumT>& info,
                                        int &betAmount) {
    const int hand = handClass(info);
    if (hand < 0) return FOLD;
    const auto has = [&](const preflop::HandMask& mask) {
        return mask.test(static_cast<std::size_t>(hand));
    };
    const auto roll = [&](int percent) { return pct() < percent; };
    const int depth = depthBucket(info);
    const int behind = playersBehind(info);
    const bool ip = info.inPosition;
    const int bb = info.bigBlind > 0 ? info.bigBlind : 2;
    const int ctc = info.chipsToCall;
    const int raises = info.raiseCount;
    const int committed = info.committedThisStreet;

    // <=15BB：push/fold，减少投机跟注。
    if (depth == 0) {
        if (raises == 0) {
            if (ctc == 0) {
                if (info.limpers > 0 && has(preflop::bbIsoRange(0))) {
                    betAmount = info.maxRaise;
                    return RAISE;
                }
                return CALL; // 大盲过牌
            }
            if (has(preflop::openRange(0, behind))) {
                betAmount = info.maxRaise;
                return RAISE;
            }
            return FOLD;
        }
        if (has(preflop::fourBetShoveRange(depth))) {
            if (info.maxRaise > ctc) {
                betAmount = info.maxRaise;
                return RAISE;
            }
            return CALL;
        }
        const double equity = info.winRate / 100.0;
        const int totalPot = info.pot + ctc;
        const double potOdds = totalPot > 0
            ? static_cast<double>(ctc) / totalPot : 1.0;
        return equity >= potOdds + 0.02 ? CALL : FOLD;
    }

    // 面对全下（或跟注即全下）：按范围胜率与底池赔率决策。
    if (raises >= 1
        && (info.facingAllIn
            || (info.maxRaise > 0 && ctc >= info.maxRaise))) {
        const double equity = info.winRate / 100.0;
        const int totalPot = info.pot + ctc;
        const double potOdds = totalPot > 0
            ? static_cast<double>(ctc) / totalPot : 1.0;
        return equity >= potOdds + 0.02 ? CALL : FOLD;
    }

    if (raises == 0) {
        if (ctc == 0) {
            // 大盲面对 limper：强牌隔离加注，否则过牌。
            if (info.limpers > 0 && has(preflop::bbIsoRange(depth))) {
                const int target = (3 + info.limpers) * bb;
                betAmount = target - committed;
                return RAISE;
            }
            return CALL;
        }
        if (has(preflop::openRange(depth, behind))) {
            // EP/MP/SB 3BB；CO/BTN 2.5BB；每个 limper +1BB。
            const double base = (behind >= 4 || behind == 1) ? 3.0 : 2.5;
            int target = static_cast<int>(
                std::llround((base + info.limpers) * bb));
            target = std::max(target, info.currentBet + 1);
            betAmount = target - committed;
            return RAISE;
        }
        if (info.limpers >= 2 && behind >= 1 && behind <= 3
            && has(preflop::overlimpRange(depth))) {
            return CALL;
        }
        return FOLD;
    }

    const int raiserBehind = info.preflopAggressorBehind >= 0
        ? info.preflopAggressorBehind : 4;
    if (raises == 1) {
        const bool pureThreeBet = has(preflop::threeBetRange(depth, raiserBehind));
        const bool mixedThreeBet = has(preflop::threeBetMixedRange(depth, raiserBehind));
        if (pureThreeBet || (mixedThreeBet && roll(50))) {
            const int current = std::max(info.currentBet, bb);
            const int target = current * (ip ? 3 : 4);
            betAmount = target - committed;
            return RAISE;
        }
        if (has(preflop::callOpenRange(depth, behind, raiserBehind, ip))) {
            return CALL;
        }
        return FOLD;
    }
    if (raises == 2) {
        if (has(preflop::fourBetRange(depth))) {
            const int target = static_cast<int>(
                std::llround(info.currentBet * (ip ? 2.5 : 3.0)));
            betAmount = target - committed;
            return RAISE;
        }
        if (has(preflop::callThreeBetRange(depth, ip))) return CALL;
        return FOLD;
    }
    // 面对 4bet 及以上：5bet 全下或跟注。
    if (has(preflop::fourBetShoveRange(depth))) {
        if (info.maxRaise > 0) {
            betAmount = info.maxRaise;
            return RAISE;
        }
        return CALL;
    }
    if (has(preflop::callFourBetRange(depth, ip))) return CALL;
    return FOLD;
}

template<typename NumT>
ACTION BotPlayer<NumT>::standardPostflop(const gameInfo<NumT>& info,
                                         int &betAmount) {
    const int street = info.stateCode;
    if (street < 1 || street > 3) return FOLD;

    const double equity = std::clamp(info.winRate / 100.0, 0.0, 1.0);
    const int toCall = info.chipsToCall;
    const int pot = std::max(0, info.pot);
    const int opponents = info.nonFoldedPlayers > 1
        ? info.nonFoldedPlayers - 1
        : std::max(1, info.playerNum - 1);
    const bool ip = info.inPosition;
    const auto features = analyzePostflop(info);
    const bool allInCommit = info.facingAllIn
        || (info.maxRaise > 0 && toCall * 2 >= info.maxRaise);
    const double realization = equityRealization(
        street, ip, opponents, features.strongDraw, info.spr, allInCommit);
    const double realized = equity * realization;
    const double potOdds = (pot + toCall) > 0
        ? static_cast<double>(toCall) / (pot + toCall) : 1.0;
    double callMargin = ip ? 0.0 : 0.02;
    if (opponents == 2) callMargin += 0.03;
    else if (opponents >= 3) callMargin += 0.06;
    const double valueThreshold = valueBetThreshold(street, opponents);
    const int bb = info.bigBlind > 0 ? info.bigBlind : 2;
    const bool canRaise = std::find(info.legalActions.begin(),
                                    info.legalActions.end(), RAISE)
        != info.legalActions.end();
    const auto roll = [&](double probability) {
        return pct() < static_cast<int>(std::lround(probability * 100.0));
    };
    const auto makeBet = [&](double potFraction) {
        const double raw = std::max(1.0, static_cast<double>(pot) * potFraction);
        const long long rounded = static_cast<long long>(std::llround(raw));
        return static_cast<int>(std::min<long long>(rounded, INT_MAX));
    };
    const auto setBet = [&](int targetStreetTotal) {
        betAmount = targetStreetTotal - info.committedThisStreet;
    };
    const auto setRaiseFromCurrent = [&](double multiplier) {
        const int current = std::max(info.currentBet, bb);
        int target = static_cast<int>(
            std::llround(static_cast<double>(current) * multiplier));
        if (target <= current) target = current + std::max(1, current);
        betAmount = target - info.committedThisStreet;
        if (info.maxRaise > 0
            && betAmount >= static_cast<int>(info.maxRaise * 0.6)) {
            betAmount = info.maxRaise; // 避免留下尴尬筹码，直接全下
        }
    };

    if (toCall > 0) {
        // 1) 价值加注
        if (equity >= valueThreshold + 0.07 && canRaise) {
            setRaiseFromCurrent(ip ? 2.5 : 3.0);
            return RAISE;
        }
        // 2) 单挑强听牌半诈唬加注
        if (opponents == 1 && features.strongDraw && equity >= 0.25
            && canRaise && roll(ip ? 0.25 : 0.10)) {
            setRaiseFromCurrent(ip ? 2.5 : 3.0);
            return RAISE;
        }
        // 3) 跟注 / 弃牌
        if (realized >= potOdds + callMargin) return CALL;
        return FOLD;
    }

    // 无人下注：价值下注
    if (equity >= valueThreshold) {
        double fraction = 0.6;
        if (street == 1) {
            if (opponents >= 2) fraction = 2.0 / 3.0;
            else if (features.texture == kTextureDry) fraction = 1.0 / 3.0;
            else if (features.texture == kTextureDynamic) fraction = 0.5;
            else fraction = 2.0 / 3.0;
        } else if (street == 2) {
            fraction = opponents >= 2 ? 2.0 / 3.0 : 0.6;
        } else {
            if (opponents >= 2) {
                fraction = 0.7;
            } else if (equity >= 0.85 && roll(0.10)) {
                fraction = 1.0; // 低频极化 overbet
            } else if (equity >= valueThreshold + 0.15) {
                fraction = 2.0 / 3.0;
            } else if (equity < valueThreshold + 0.08) {
                fraction = 1.0 / 3.0; // 薄价值
            } else {
                fraction = 0.5;
            }
        }
        const int bet = makeBet(fraction);
        setBet(info.currentBet + bet);
        return RAISE;
    }

    // 强听牌半诈唬下注（单挑）
    if (street < 3 && features.strongDraw && opponents == 1
        && equity >= 0.25 && roll(ip ? 0.55 : 0.35)) {
        const int bet = makeBet(0.6);
        setBet(info.currentBet + bet);
        return RAISE;
    }

    // 翻牌持续下注：空气/中等牌按牌面纹理的小频率下注。
    if (street == 1 && info.isPreflopAggressor) {
        double probability = 0.0;
        double fraction = 1.0 / 3.0;
        if (opponents >= 2) {
            probability = equity >= 0.45 ? (ip ? 0.20 : 0.10) : 0.0;
            fraction = 2.0 / 3.0;
        } else if (features.texture == kTextureDry) {
            fraction = 1.0 / 3.0;
            if (ip) {
                probability = equity >= 0.35 ? 0.45 : 0.12;
            } else {
                probability = equity >= 0.40 ? 0.30 : 0.0;
            }
        } else if (features.texture == kTextureDynamic) {
            fraction = 0.5;
            probability = equity >= 0.40 ? (ip ? 0.35 : 0.20) : 0.0;
        } else {
            fraction = 2.0 / 3.0;
            probability = equity >= 0.45 ? (ip ? 0.20 : 0.10) : 0.0;
        }
        if (probability > 0.0 && roll(probability)) {
            const int bet = makeBet(fraction);
            setBet(info.currentBet + bet);
            return RAISE;
        }
    }

    // 河牌诈唬：bluffShare ≈ 0.8 * B / (P + 2B)；选 1/2 底池，
    // 约 20% 频率；OOP 减半。仅单挑、低摊牌价值牌。
    if (street == 3 && opponents == 1 && equity < 0.35
        && info.handType.rank <= ONE_PAIR) {
        const double bluffShare = 0.8 * 0.5 / (1.0 + 1.0);
        const double probability = ip ? bluffShare : bluffShare * 0.5;
        if (roll(probability)) {
            const int bet = makeBet(0.5);
            setBet(info.currentBet + bet);
            return RAISE;
        }
    }

    return CALL; // 过牌/check
}

// ============================================================
//                   Preflop decision tree
// ============================================================
template<typename NumT>
ACTION BotPlayer<NumT>::actPreflop(const gameInfo<NumT>& info, int &betAmount, bool mw) {
    // ---- Abstract information ----
    int score = calcPreflopScore(info);
    HandTier tier = getTier(score);
    int ctc = info.chipsToCall;
    bool lp = info.positionStr == " C O " || info.positionStr == "  D  ";
    bool sb = info.positionStr == " S B ";
    bool bb = info.positionStr == " B B ";

    // ---- Scenario A: can check for free (BB with no raise) ----
    if (ctc == 0) {
        if (g_log) g_log->writeLine("\t[决策] 翻前-场景A：可免费过牌，当前tier=" + std::to_string(tier));
        if (tier >= TIER_PREMIUM) {
            if (g_log) g_log->writeLine("\t\t[决策] → 手牌顶级（tier≥PREMIUM），加注隔离");
            betAmount = info.pot + 4;
            return RAISE;
        }
        if (tier >= TIER_STRONG && pct() < 30) {
            if (g_log) g_log->writeLine("\t\t[决策] → 手牌强（tier≥STRONG），30%频率加注隔离");
            betAmount = info.pot + 4;
            return RAISE;
        }
        if (g_log) g_log->writeLine("\t\t[决策] → 手牌弱，过牌");
        return CALL;
    }

    // ---- Scenario B: facing blinds (raiseCount == 0, ctc > 0) ----
    if (info.raiseCount == 0) {
        if (g_log) g_log->writeLine("\t[决策] 翻前-场景B：面对盲注（无人加注），ctc=" + std::to_string(ctc) + " tier=" + std::to_string(tier) + " 多人底池=" + (mw ? "是" : "否"));
        if (tier >= TIER_PREMIUM) {
            if (g_log) g_log->writeLine("\t\t[决策] → 顶级牌（PREMIUM），" + std::string(lp ? "4倍" : "3倍") + "加注");
            betAmount = ctc * (3 + (lp ? 1 : 0)) + 2;
            return RAISE;
        }
        if (tier >= TIER_STRONG) {
            if (lp) {
                if (g_log) g_log->writeLine("\t\t[决策] → 强牌+有利位置，3倍加注+2");
                betAmount = ctc * 3 + 2;
                return RAISE;
            } else {
                if (pct() < 30) {
                    if (g_log) g_log->writeLine("\t\t[决策] → 强牌+不利位置，30%频率加注");
                    betAmount = ctc * 3 + 2;
                    return RAISE;
                }
            }
            if (g_log) g_log->writeLine("\t\t[决策] → 强牌+不利位置，平跟");
            return CALL;
        }
        if (tier >= TIER_PLAYABLE) {
            if (bb) {
                if (g_log) g_log->writeLine("\t\t[决策] → 可玩牌+大盲，过牌");
                return CALL;
            }
            if (sb) {
                if (mw && pct() < 85) {
                    if (g_log) g_log->writeLine("\t\t[决策] → 可玩牌+小盲+多人池+85%弃牌");
                    return FOLD;
                }
                if (g_log) g_log->writeLine("\t\t[决策] → 可玩牌+小盲，补齐");
                return CALL;
            }
            if (lp) {
                int stealPct = mw ? 20 : 35;
                if (pct() < stealPct) {
                    if (g_log) g_log->writeLine("\t\t[决策] → 可玩牌+有利位置+" + std::to_string(stealPct) + "%偷鸡，加注");
                    betAmount = ctc * 3 + 2;
                    return RAISE;
                }
            }
            if (g_log) g_log->writeLine("\t\t[决策] → 可玩牌但位置/概率不合适，弃牌");
            return FOLD;
        }
        if (tier >= TIER_MARGINAL) {
            if (bb) {
                int defPct = mw ? 30 : 45;
                if (pct() < defPct) {
                    if (g_log) g_log->writeLine("\t\t[决策] → 边缘牌+大盲+" + std::to_string(defPct) + "%概率，过牌");
                    return CALL;
                }
            }
            if (sb) {
                int callPct = mw ? 15 : 55;
                if (pct() < callPct) {
                    if (g_log) g_log->writeLine("\t\t[决策] → 边缘牌+小盲+" + std::to_string(callPct) + "%概率，补齐");
                    return CALL;
                }
            }
        }
        if (g_log) g_log->writeLine("\t\t[决策] → 牌力不足，弃牌");
        return FOLD;
    }

    // ---- Scenario C: facing ONE raise (raiseCount == 1) ----
    if (info.raiseCount == 1) {
        if (g_log) g_log->writeLine("\t[决策] 翻前-场景C：面对一次加注，tier=" + std::to_string(tier) + " 多人底池=" + (mw ? "是" : "否"));

        if (tier >= TIER_PREMIUM) {
            if (g_log) g_log->writeLine("\t\t[决策] → 顶级牌，3倍反加");
            betAmount = ctc * 3 + 2;
            return RAISE;
        }
        if (tier >= TIER_STRONG) {
            int raiseFreq = mw ? 15 : 40;
            if (pct() < raiseFreq) {
                if (g_log) g_log->writeLine("\t\t[决策] → 强牌, " + std::to_string(raiseFreq) + "%频率加注");
                betAmount = ctc * 3 + 2;
                return RAISE;
            }
            return CALL;
        }
        if (tier >= TIER_PLAYABLE) {
            int callFreq = mw ? 30 : 70;
            if (pct() < callFreq) {
                if (g_log) g_log->writeLine("\t\t[决策] → 可玩牌" + std::to_string(callFreq) + "%频率平跟");
                return CALL;
            }
        }
        if (g_log) g_log->writeLine("\t\t[决策] → 牌力不足，弃牌");
        return FOLD;
    }

    // ---- Scenario D: facing 3-bet or more (raiseCount >= 2) ----
    if (g_log) g_log->writeLine("\t[决策] 翻前-场景D：面对3-bet及以上，tier=" + std::to_string(tier) + " 多人底池=" + (mw ? "是" : "否"));
    if (tier >= TIER_PREMIUM) {
        int raiseFreq = mw ? 80 : 50;
        if (pct() < raiseFreq) {
            if (g_log) g_log->writeLine("\t\t[决策] → 顶级牌+" + std::to_string(raiseFreq) + "%频率，3倍反加");
            betAmount = info.chipsToCall * 3 + 2;
            return RAISE;
        }
        if (g_log) g_log->writeLine("\t\t[决策] → 顶级牌，平跟");
        return CALL;
    }
    if (tier >= TIER_STRONG) {
        int callFreq = mw ? 20 : 60;
        if (pct() < callFreq) {
            if (g_log) g_log->writeLine("\t\t[决策] → 强牌+" + std::to_string(callFreq) + "%频率，平跟买牌");
            return CALL;
        }
    }
    if (g_log) g_log->writeLine("\t\t[决策] → 牌力不足/考虑频率因素，最终弃牌");
    return FOLD;
}

// ============================================================
//                   Flop decision tree
// ============================================================
template<typename NumT>
ACTION BotPlayer<NumT>::actFlop(const gameInfo<NumT>& info, int &betAmount, bool mw) {
    int ctc = info.chipsToCall;
    int pot = info.pot;
    double wr = info.winRate;

    if (g_log) g_log->writeLine("\t[决策] 翻牌：ctc=" + std::to_string(ctc) + " wr=" + std::to_string((int)wr) + "% 多人底池=" + (mw ? "是" : "否"));

    if (ctc == 0) {
        if (mw) {
            if (wr > 70) {
                if (g_log) g_log->writeLine("\t\t[决策] → wr>70% 多人池，价值下注50%");
                betAmount = std::max((int)(pot * 0.5), 6);
                return RAISE;
            }
            if (pct() < 6) {
                if (g_log) g_log->writeLine("\t\t[决策] → 6%概率半诈唬40%");
                betAmount = std::max((int)(pot * 0.4), 6);
                return RAISE;
            }
            if (g_log) g_log->writeLine("\t\t[决策] → 过牌");
            return CALL;
        } else {
            if (wr > 55) {
                if (g_log) g_log->writeLine("\t\t[决策] → wr>55%，价值下注60%");
                betAmount = std::max((int)(pot * 0.6), 6);
                return RAISE;
            }
            if (wr > 40) {
                if (pct() < 30) {
                    if (g_log) g_log->writeLine("\t\t[决策] → wr>40%+30%持续下注45%");
                    betAmount = std::max((int)(pot * 0.45), 6);
                    return RAISE;
                }
                if (g_log) g_log->writeLine("\t\t[决策] → wr>40%+概率不足，过牌");
                return CALL;
            }
            if (wr > 25 && pct() < 12) {
                if (g_log) g_log->writeLine("\t\t[决策] → wr>25%+12%半诈唬50%");
                betAmount = std::max((int)(pot * 0.5), 6);
                return RAISE;
            }
            if (pct() < 8) {
                if (g_log) g_log->writeLine("\t\t[决策] → 8%纯诈唬60%");
                betAmount = std::max((int)(pot * 0.6), 6);
                return RAISE;
            }
            if (g_log) g_log->writeLine("\t\t[决策] → 过牌");
            return CALL;
        }
    }

    // ---- Facing a bet ----
    const std::int64_t potTotal = static_cast<std::int64_t>(pot) + ctc;
    const int potOdds = potTotal > 0
        ? static_cast<int>(100LL * ctc / potTotal) : 0;
    if (g_log) g_log->writeLine("\t[决策] 翻牌-面对下注: potOdds=" + std::to_string(potOdds) + "%");

    if (mw) {
        if (wr > 70) {
            if (pct() < 50) {
                if (g_log) g_log->writeLine("\t\t[决策] → wr>70%+50%概率，价值加注");
                betAmount = ctc * 3 + (int)(pot * 0.5);
                return RAISE;
            }
            if (g_log) g_log->writeLine("\t\t[决策] → wr>70%+概率未中，平跟");
            return CALL;
        }
        if (wr > potOdds + 12) {
            if (g_log) g_log->writeLine("\t\t[决策] → 赔率好（+12%），平跟");
            return CALL;
        }
        if (wr > potOdds + 5 && pct() < 15) {
            if (g_log) g_log->writeLine("\t\t[决策] → 略低于高赔率门槛+15%概率，诈唬加注(增加raise频率)");
            betAmount = ctc * 3;
            return RAISE;
        }
        if (pct() < 3) {
            if (g_log) g_log->writeLine("\t\t[决策] → 3%纯诈唬");
            betAmount = ctc * 3;
            return RAISE;
        }
        if (g_log) g_log->writeLine("\t\t[决策] → 多人池防守不足，弃牌");
        return FOLD;
    } else {
        if (wr > 60) {
            if (pct() < 70) {
                if (g_log) g_log->writeLine("\t\t[决策] → wr>60%+70%概率，反加");
                betAmount = ctc * 3 + (int)(pot * 0.5);
                return RAISE;
            }
            if (g_log) g_log->writeLine("\t\t[决策] → wr>60%+概率未中，平跟");
            return CALL;
        }
        if (wr > potOdds + 5) {
            if (g_log) g_log->writeLine("\t\t[决策] → 正期望赔率，平跟");
            return CALL;
        }
        if (wr > potOdds - 8 && pct() < 10) {
            if (g_log) g_log->writeLine("\t\t[决策] → 略低赔率+10%诈唬加注");
            betAmount = ctc * 3;
            return RAISE;
        }
        if (pct() < 6) {
            if (g_log) g_log->writeLine("\t\t[决策] → 6%纯诈唬");
            betAmount = ctc * 3;
            return RAISE;
        }
        if (g_log) g_log->writeLine("\t\t[决策] → 无利可图，弃牌");
        return FOLD;
    }
}

// ============================================================
//                   Turn decision tree
// ============================================================
template<typename NumT>
ACTION BotPlayer<NumT>::actTurn(const gameInfo<NumT>& info, int &betAmount, bool mw) {
    int ctc = info.chipsToCall;
    int pot = info.pot;
    double wr = info.winRate;

    if (g_log) g_log->writeLine("\t[决策] 转牌：ctc=" + std::to_string(ctc) + " wr=" + std::to_string((int)wr) + "% 多人底池=" + (mw ? "是" : "否"));

    if (ctc == 0) {
        if (mw) {
            if (wr > 75) {
                if (g_log) g_log->writeLine("\t\t[决策] → wr>75% 多人池，价值下注60%");
                betAmount = std::max((int)(pot * 0.6), 6);
                return RAISE;
            }
            if (pct() < 4) {
                if (g_log) g_log->writeLine("\t\t[决策] → 4%概率诈唬50%");
                betAmount = std::max((int)(pot * 0.5), 6);
                return RAISE;
            }
            if (g_log) g_log->writeLine("\t\t[决策] → 过牌");
            return CALL;
        } else {
            if (wr > 60) {
                if (g_log) g_log->writeLine("\t\t[决策] → wr>60%，价值下注65%");
                betAmount = std::max((int)(pot * 0.65), 6);
                return RAISE;
            }
            if (wr > 50) {
                if (pct() < 20) {
                    if (g_log) g_log->writeLine("\t\t[决策] → wr>50%+20%持续下注50%");
                    betAmount = std::max((int)(pot * 0.5), 6);
                    return RAISE;
                }
                return CALL;
            }
            if (pct() < 8) {
                if (g_log) g_log->writeLine("\t\t[决策] → 8%诈唬55%");
                betAmount = std::max((int)(pot * 0.55), 6);
                return RAISE;
            }
            if (pct() < 5) {
                if (g_log) g_log->writeLine("\t\t[决策] → 5%纯诈唬60%");
                betAmount = std::max((int)(pot * 0.6), 6);
                return RAISE;
            }
            if (g_log) g_log->writeLine("\t\t[决策] → 过牌");
            return CALL;
        }
    }

    // ---- Facing a bet on Turn ----
    const std::int64_t potTotal = static_cast<std::int64_t>(pot) + ctc;
    const int potOdds = potTotal > 0
        ? static_cast<int>(100LL * ctc / potTotal) : 0;
    if (g_log) g_log->writeLine("\t[决策] 转牌-面对下注: potOdds=" + std::to_string(potOdds) + "%");

    if (mw) {
        if (wr > 75) {
            if (pct() < 40) {
                if (g_log) g_log->writeLine("\t\t[决策] → wr>75%+40%概率，价值加注");
                betAmount = ctc * 3 + (int)(pot * 0.5);
                return RAISE;
            }
            return CALL;
        }
        if (wr > potOdds + 10) {
            if (g_log) g_log->writeLine("\t\t[决策] → 赔率好（+10%），平跟");
            return CALL;
        }
        if (wr > potOdds + 3 && pct() < 12) {
            if (g_log) g_log->writeLine("\t\t[决策] → 略低高门槛+12%概率，诈唬加注(增加raise频率)");
            betAmount = ctc * 3;
            return RAISE;
        }
        if (pct() < 2) {
            if (g_log) g_log->writeLine("\t\t[决策] → 2%纯诈唬");
            betAmount = ctc * 3;
            return RAISE;
        }
        if (g_log) g_log->writeLine("\t\t[决策] → 多人池无利可图，弃牌");
        return FOLD;
    } else {
        if (wr > 60) {
            if (pct() < 65) {
                if (g_log) g_log->writeLine("\t\t[决策] → wr>60%+65%概率，反加");
                betAmount = ctc * 3 + (int)(pot * 0.5);
                return RAISE;
            }
            return CALL;
        }
        if (wr > potOdds + 3) {
            if (g_log) g_log->writeLine("\t\t[决策] → 正期望赔率+3%，平跟");
            return CALL;
        }
        if (wr > potOdds - 5 && pct() < 8) {
            if (g_log) g_log->writeLine("\t\t[决策] → 略低赔率+8%诈唬加注");
            betAmount = ctc * 3;
            return RAISE;
        }
        if (pct() < 5) {
            if (g_log) g_log->writeLine("\t\t[决策] → 5%纯诈唬");
            betAmount = ctc * 3;
            return RAISE;
        }
        if (g_log) g_log->writeLine("\t\t[决策] → 无利可图，弃牌");
        return FOLD;
    }
}

// ============================================================
//                   River decision tree
// ============================================================
template<typename NumT>
ACTION BotPlayer<NumT>::actRiver(const gameInfo<NumT>& info, int &betAmount, bool mw) {
    int ctc = info.chipsToCall;
    int pot = info.pot;
    double wr = info.winRate;

    if (g_log) g_log->writeLine("\t[决策] 河牌：ctc=" + std::to_string(ctc) + " wr=" + std::to_string((int)wr) + "% 多人底池=" + (mw ? "是" : "否"));

    if (ctc == 0) {
        if (mw) {
            if (wr > 96) {
                if (g_log) g_log->writeLine("\t\t[决策] → wr>96% 多人池，价值下注70%");
                betAmount = std::max((int)(pot * 0.7), 6);
                return RAISE;
            }
            if (wr > 80) {
                if (pct() < 30) {
                    if (g_log) g_log->writeLine("\t\t[决策] → wr>80%+30%频率，价值下注60%");
                    betAmount = std::max((int)(pot * 0.6), 6);
                    return RAISE;
                }
                if (g_log) g_log->writeLine("\t\t[决策] → wr>80%，多人chip池，求摊牌");
                return CALL;
            }
            if (pct() < 2) {
                if (g_log) g_log->writeLine("\t\t[决策] → 2%纯诈唬");
                betAmount = std::max((int)(pot * 0.5), 6);
                return RAISE;
            }
            if (g_log) g_log->writeLine("\t\t[决策] → 过牌");
            return CALL;
        } else {
            if (wr > 90) {
                if (g_log) g_log->writeLine("\t\t[决策] → wr>90%，价值下注75%");
                betAmount = std::max((int)(pot * 0.75), 6);
                return RAISE;
            }
            if (wr > 65) {
                if (g_log) g_log->writeLine("\t\t[决策] → wr>65%，价值下注70%");
                betAmount = std::max((int)(pot * 0.7), 6);
                return RAISE;
            }
            if (wr > 50) {
                if (pct() < 25) {
                    if (g_log) g_log->writeLine("\t\t[决策] → wr>50%+25%薄价值下注55%");
                    betAmount = std::max((int)(pot * 0.55), 6);
                    return RAISE;
                }
                if (g_log) g_log->writeLine("\t\t[决策] → wr>50%，双人chip池，求摊牌");
                return CALL;
            }
            if (pct() < 5) {
                if (g_log) g_log->writeLine("\t\t[决策] → 5%纯诈唬");
                betAmount = std::max((int)(pot * 0.5), 6);
                return RAISE;
            }
            if (g_log) g_log->writeLine("\t\t[决策] → 过牌");
            return CALL;
        }
    }

    // ---- Facing a bet on River ----
    const std::int64_t potTotal = static_cast<std::int64_t>(pot) + ctc;
    const int potOdds = potTotal > 0
        ? static_cast<int>(100LL * ctc / potTotal) : 0;
    if (g_log) g_log->writeLine("\t[决策] 河牌-面对下注: potOdds=" + std::to_string(potOdds) + "%" + "多人底池=" + (mw ? "是" : "否"));

    if (mw) {
        if (wr > 97) {
            if (g_log) g_log->writeLine("\t\t[决策] → wr>97%，价值反加注");
            betAmount = ctc * 2 + (int)(pot * 0.3);
            return RAISE;
        }
        if (wr > 80) {
            if (pct() < 15) {
                if (g_log) g_log->writeLine("\t\t[决策] → wr>80%+15%概率，加注隔离");
                betAmount = ctc * 2 + (int)(pot * 0.3);
                return RAISE;
            }
            if (g_log) g_log->writeLine("\t\t[决策] → wr>80%，求摊牌");
            return CALL;
        }
        if (wr > potOdds + 20 && pct() < 45) {
            if (g_log) g_log->writeLine("\t\t[决策] → 赔率足够好（+20%），45%频率平跟");
            return CALL;
        }
        if (pct() < 3) {
            if (g_log) g_log->writeLine("\t\t[决策] → 3%频率纯诈唬");
            betAmount = ctc * 2 + (int)(pot * 0.3);
            return RAISE;
        }
        if (g_log) g_log->writeLine("\t\t[决策] → 河牌无利可图，弃牌");
        return FOLD;
    } else {
        if (wr > 90) {
            if (g_log) g_log->writeLine("\t\t[决策] → wr>90%，价值反加注");
            betAmount = ctc * 2 + (int)(pot * 0.3);
            return RAISE;
        }
        if (wr > 75) {
            if (pct() < 50) {
                if (g_log) g_log->writeLine("\t\t[决策] → wr>75%+50%概率，反加");
                betAmount = ctc * 2 + (int)(pot * 0.3);
                return RAISE;
            }
            if (g_log) g_log->writeLine("\t\t[决策] → wr>75%，摊牌");
            return CALL;
        }
        if (wr > potOdds + 8 && pct() < 60) {
            if (g_log) g_log->writeLine("\t\t[决策] → 正期望赔率+8%，60%频率平跟");
            return CALL;
        }
        if (wr > potOdds && pct() < 20) {
            if (g_log) g_log->writeLine("\t\t[决策] → 正期望赔率，20%频率平跟");
            return CALL;
        }
        if (pct() < 15) {
            if (g_log) g_log->writeLine("\t\t[决策] → 15%频率纯诈唬");
            betAmount = ctc * 2 + (int)(pot * 0.3);
            return RAISE;
        }
        if (g_log) g_log->writeLine("\t\t[决策] → 河牌无利可图，弃牌");
        return FOLD;
    }
}

template class BotPlayer<CARDNUM>;
template class BotPlayer<SHORT_CARDNUM>;
