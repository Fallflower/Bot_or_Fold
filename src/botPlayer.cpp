#include "botPlayer.h"
#include "baselineRanges.h"
#include "holdemPostflop.h"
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
namespace postflop = holdem::postflop;

namespace {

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

// 开局加注基础尺度（BB 单位），按深度与位置。短码（<=40BB）开得更小，
// 让翻后有效筹码仍可玩。depth>=2 保持既有 3BB/2.5BB 规则。
double openRaiseBaseBB(int depth, int behind) {
    if (depth <= 1) {
        return (behind >= 4 || behind == 1) ? 2.5 : 2.2;
    }
    return (behind >= 4 || behind == 1) ? 3.0 : 2.5;
}

// commit-aware 加注阈值：若本次加注投入达到 maxRaise 的该比例（即接近套池/
// SPR<1），直接全下，避免留下尴尬的剩余筹码。阈值为命名常量，便于对弈调参。
constexpr double kCommitRaiseFraction = 0.55;

int commitAwareRaise(int maxRaise, int rawAmount) {
    if (maxRaise > 0 && rawAmount >= kCommitRaiseFraction * maxRaise) {
        return maxRaise;
    }
    return rawAmount;
}

// 深码（>=40BB）4bet 中的纯诈唬牌（A5s/A4s）：以混合频率处理，避免把整个
// 诈唬部分 100% 自动 4bet。仅解析一次（静态缓存）。
const preflop::HandMask& deepFourBetBluff() {
    static const preflop::HandMask mask = preflop::parseRange("A5s, A4s");
    return mask;
}

// ---- 翻后加注 / 诈唬参数常量（集中便于对弈校准）----
// 底池比例加注：价值加注 flop/turn IP 0.65 / OOP 0.70、river 0.75；
// 半诈唬加注 0.55；多人池 0.70。
constexpr double kValueRaiseFlopTurnIp = 0.65;
constexpr double kValueRaiseFlopTurnOop = 0.70;
constexpr double kValueRaiseRiverFrac = 0.75;
constexpr double kSemiBluffRaiseFrac = 0.55;
constexpr double kMultiwayRaiseFrac = 0.70;
// 面对 >=3 次加注：仅超强牌力继续加注。
constexpr double kSuperStrongEquity = 0.85;
// ACE 在 CARDNUM / SHORT_CARDNUM 中取值均为 12。
constexpr int kAceRankValue = 12;

// 河牌诈唬频率：理论比例 f/(1+2f) 为下注范围中诈唬的目标占比（对手跟注的
// 盈亏平衡点），再按 Bot 下注范围中价值牌的近似占比换算为单手概率；IP 限
// 制在 [0.05, 0.35]，OOP 减半；持有 A（阻断对手强范围/弃牌候选）略降频。
double riverBluffProbability(double betFraction, bool inPosition,
                             bool holdsAce) {
    constexpr double kValueShare = 0.40; // 下注范围中价值牌的近似占比
    constexpr double kMinIp = 0.05;
    constexpr double kMaxIp = 0.35;
    constexpr double kAceBlockerFactor = 0.90;
    const double share = betFraction / (1.0 + 2.0 * betFraction);
    // 下注范围中诈唬占比 = share、价值牌 = kValueShare →
    // 全部手牌中诈唬占比 = share*kValueShare/(1-share)；
    // 弱牌在全部手牌中占比 = 1-kValueShare → 单手概率。
    const double perHand = share * kValueShare
        / ((1.0 - share) * (1.0 - kValueShare));
    double p = std::clamp(perHand, kMinIp, kMaxIp);
    if (!inPosition) p *= 0.5;
    if (holdsAce) p *= kAceBlockerFactor;
    return p;
}

// ---- 对手统计适配（Phase 6 / P2-2）----
// 阈值与调整幅度集中为命名常量，便于对弈校准。画像中性（全 0）时以下
// 分支均不触发，行为与 v4 基线完全一致，保证纯 Bot 自对弈不受影响。
constexpr double kAggressionHighThreshold = 0.60;  // 视为高侵略性的阈值
constexpr double kAggrValueThresholdDelta = 0.05;  // 高侵略性：降低价值下注阈值
constexpr double kAggrCallMarginDelta = 0.03;      // 高侵略性：调高跟注保证金
constexpr double kFoldToCbetHighThreshold = 0.55;  // 视为高 fold-to-cbet 的阈值
constexpr double kFoldToCbetBoostFactor = 1.5;     // 高 fold-to-cbet：c-bet 频率倍率
constexpr double kFoldToCbetProbCap = 0.90;        // c-bet 频率上限（避免必然下注）
constexpr double kCallingStationVpip = 0.55;       // 跟注站判定：高 VPIP
constexpr double kCallingStationPfr = 0.20;        // 跟注站判定：低 PFR
constexpr double kCallingStationBluffFactor = 0.5; // 跟注站：诈唬频率倍率

// 跟注站：频繁入池但很少翻前加注（跟得多、不 raise）。
bool isCallingStation(const OpponentProfile& profile) {
    return profile.vpip >= kCallingStationVpip
        && profile.pfr <= kCallingStationPfr;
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
    const int raiserBehind = info.preflopAggressorBehind >= 0
        ? info.preflopAggressorBehind : 4;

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
                betAmount = info.maxRaise; // push/fold：直接全下
                return RAISE;
            }
            return FOLD;
        }
        // 面对加注：re-shove 范围内的牌直接推，否则按胜率/赔率决策。
        const bool canShove = (raises == 1)
            ? has(preflop::threeBetShoveRange(0, raiserBehind))
            : has(preflop::fourBetShoveRange(depth));
        if (canShove) {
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

    // 15-40BB 短码分支（P0-2）：价值为主的 3bet/4bet，不做套池后被弃的小额
    // 纯诈唬加注；加注尺度走 commit-aware。
    if (depth == 1) {
        if (raises == 0) {
            if (ctc == 0) {
                // 大盲面对 limper：强牌隔离加注，否则过牌。
                if (info.limpers > 0 && has(preflop::bbIsoRange(1))) {
                    const int target = (3 + info.limpers) * bb;
                    betAmount = commitAwareRaise(
                        info.maxRaise, target - committed);
                    return RAISE;
                }
                return CALL;
            }
            const bool facingLimp = info.limpers > 0;
            const preflop::HandMask openMask = facingLimp
                ? preflop::isoRange(1, behind)
                : preflop::openRange(1, behind);
            if (has(openMask)) {
                const double base = openRaiseBaseBB(1, behind);
                int target = static_cast<int>(
                    std::llround((base + info.limpers) * bb));
                target = std::max(target, info.currentBet + 1);
                betAmount = commitAwareRaise(info.maxRaise, target - committed);
                return RAISE;
            }
            if (info.limpers >= 1 && behind >= 1 && behind <= 3
                && has(preflop::overlimpRange(1))) {
                return CALL;
            }
            return FOLD;
        }
        if (raises == 1) {
            // 面对开局：价值为主的 3bet（短码诈唬已收窄）；若 3bet 会套池则
            // 直接全下，否则按范围跟注/弃牌。
            const bool pureThreeBet =
                has(preflop::threeBetRange(1, raiserBehind));
            const bool mixedThreeBet =
                has(preflop::threeBetMixedRange(1, raiserBehind));
            if (pureThreeBet || (mixedThreeBet && roll(50))) {
                const int current = std::max(info.currentBet, bb);
                const double mult = (ip ? 2.75 : 3.0)
                    + static_cast<double>(info.preflopCallers);
                const int target = static_cast<int>(
                    std::llround(current * mult));
                betAmount = commitAwareRaise(
                    info.maxRaise, target - committed);
                return RAISE;
            }
            if (has(preflop::callOpenRange(1, behind, raiserBehind, ip))) {
                return CALL;
            }
            return FOLD;
        }
        if (raises == 2) {
            // 面对 3bet：直接用 4bet-shove 范围全下（不做套池后被弃的小额纯
            // 诈唬 4bet），否则跟注/弃牌。
            if (has(preflop::fourBetShoveRange(1))) {
                if (info.maxRaise > ctc) {
                    betAmount = info.maxRaise;
                    return RAISE;
                }
                return CALL;
            }
            if (has(preflop::callThreeBetRange(1, ip))) return CALL;
            return FOLD;
        }
        // raises >= 3：面对 4bet 及以上。
        if (has(preflop::fourBetShoveRange(1))) {
            if (info.maxRaise > 0) {
                betAmount = info.maxRaise;
                return RAISE;
            }
            return CALL;
        }
        if (has(preflop::callFourBetRange(1, ip))) return CALL;
        return FOLD;
    }

    // >=40BB 深码逻辑。
    if (raises == 0) {
        if (ctc == 0) {
            // 大盲面对 limper：强牌隔离加注，否则过牌。
            if (info.limpers > 0 && has(preflop::bbIsoRange(depth))) {
                const int target = (3 + info.limpers) * bb;
                betAmount = commitAwareRaise(info.maxRaise, target - committed);
                return RAISE;
            }
            return CALL;
        }
        const bool facingLimp = info.limpers > 0;
        const preflop::HandMask openMask = facingLimp
            ? preflop::isoRange(depth, behind)
            : preflop::openRange(depth, behind);
        if (has(openMask)) {
            // EP/MP/SB 3BB；CO/BTN 2.5BB；每个 limper +1BB。
            const double base = openRaiseBaseBB(depth, behind);
            int target = static_cast<int>(
                std::llround((base + info.limpers) * bb));
            target = std::max(target, info.currentBet + 1);
            betAmount = commitAwareRaise(info.maxRaise, target - committed);
            return RAISE;
        }
        if (info.limpers >= 1 && behind >= 1 && behind <= 3
            && has(preflop::overlimpRange(depth))) {
            return CALL;
        }
        return FOLD;
    }

    if (raises == 1) {
        const bool pureThreeBet = has(preflop::threeBetRange(depth, raiserBehind));
        const bool mixedThreeBet = has(preflop::threeBetMixedRange(depth, raiserBehind));
        if (pureThreeBet || (mixedThreeBet && roll(50))) {
            // 3bet 尺度：currentBet *（IP 3x / OOP 4x + preflopCallers），commit-aware。
            const int current = std::max(info.currentBet, bb);
            const double mult = (ip ? 3.0 : 4.0)
                + static_cast<double>(info.preflopCallers);
            const int target = static_cast<int>(
                std::llround(current * mult));
            betAmount = commitAwareRaise(info.maxRaise, target - committed);
            return RAISE;
        }
        if (has(preflop::callOpenRange(depth, behind, raiserBehind, ip))) {
            return CALL;
        }
        return FOLD;
    }
    if (raises == 2) {
        if (has(preflop::fourBetRange(depth))) {
            // A5s/A4s 为纯 4bet 诈唬；深码以混合频率处理，避免整个诈唬部分
            // 100% 自动 4bet。
            const bool pureBluff = has(deepFourBetBluff());
            if (!pureBluff || roll(50)) {
                const int target = static_cast<int>(
                    std::llround(info.currentBet * (ip ? 2.5 : 3.0)));
                betAmount = commitAwareRaise(info.maxRaise, target - committed);
                return RAISE;
            }
            // 被混合关掉的诈唬落入跟注/弃牌。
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
    // 对手统计适配（Phase 6）：中性画像时三个标志均为 false，行为不变。
    const OpponentProfile& profile = info.opponentProfile;
    const bool aggressiveOpponent =
        profile.aggression >= kAggressionHighThreshold;
    const bool foldsToCbet =
        profile.foldToCbet >= kFoldToCbetHighThreshold;
    const bool stationOpponent = isCallingStation(profile);
    const double bluffFactor =
        stationOpponent ? kCallingStationBluffFactor : 1.0;
    const auto features = postflop::analyzeBoard(info.handCards,
                                                 info.publicCards, street);
    const bool allInCommit = info.facingAllIn
        || (info.maxRaise > 0 && toCall * 2 >= info.maxRaise);
    // 约定：realization 仅用于跟注/弃牌与全下决策；价值下注/加注阈值使用
    // 原始胜率 equity，不使用实现率（见 PLAN Step 4.3）。
    const double realization = equityRealization(
        street, ip, opponents, features.strongDraw, info.spr, allInCommit);
    const double realized = equity * realization;
    const double potOdds = (pot + toCall) > 0
        ? static_cast<double>(toCall) / (pot + toCall) : 1.0;
    // 面对再加注（raiseCount>=2）：对手范围更强，跟注保证金更严。
    const bool facingRaise = toCall > 0 && info.raiseCount >= 2;
    double callMargin = ip ? 0.0 : 0.02;
    if (opponents == 2) callMargin += 0.03;
    else if (opponents >= 3) callMargin += 0.06;
    if (facingRaise) callMargin += 0.03;
    // 高侵略性对手：面对其下注/加注要求更强牌力才继续（调高跟注保证金）。
    if (aggressiveOpponent) callMargin += kAggrCallMarginDelta;
    double valueThreshold = valueBetThreshold(street, opponents);
    // 高侵略性对手跟注/再加注范围更宽，可用更弱的牌价值下注（降低阈值）。
    if (aggressiveOpponent) valueThreshold -= kAggrValueThresholdDelta;
    const bool canRaise = std::find(info.legalActions.begin(),
                                    info.legalActions.end(), RAISE)
        != info.legalActions.end();
    // 面对全下：禁止任何 RAISE（legalize 兜底，策略层也不产生加注意图）。
    const bool allowRaise = canRaise && !info.facingAllIn;
    const auto roll = [&](double probability) {
        return pct() < static_cast<int>(std::lround(probability * 100.0));
    };
    // 统一底池比例额度：fraction 相对 (pot + toCall) 的比例。
    // 无人下注时 toCall=0，即纯底池比例下注。
    const auto potSizedAmount = [&](double fraction) {
        const double raw = std::max(
            1.0, fraction * static_cast<double>(pot + toCall));
        const long long rounded = static_cast<long long>(std::llround(raw));
        return static_cast<int>(std::min<long long>(rounded, INT_MAX));
    };
    // 面对下注的加注额度：跟注 + 底池比例加注部分，经 commit-aware 转全下。
    const auto potRaiseAmount = [&](double fraction) {
        return commitAwareRaise(info.maxRaise,
                                toCall + potSizedAmount(fraction));
    };
    const auto setBet = [&](int targetStreetTotal) {
        betAmount = targetStreetTotal - info.committedThisStreet;
    };

    if (toCall > 0) {
        // 面对 >=3 次加注：仅超强价值牌继续加注，否则跟注/弃牌。
        if (info.raiseCount >= 3) {
            if (allowRaise && equity >= kSuperStrongEquity) {
                betAmount = potRaiseAmount(kValueRaiseRiverFrac);
                return RAISE;
            }
            return (realized >= potOdds + callMargin) ? CALL : FOLD;
        }
        // 1) 价值加注：底池比例尺度；面对再加注时阈值提高。
        const double raiseMargin = facingRaise ? 0.10 : 0.07;
        if (equity >= valueThreshold + raiseMargin && allowRaise) {
            double frac = street == 3
                ? kValueRaiseRiverFrac
                : (ip ? kValueRaiseFlopTurnIp : kValueRaiseFlopTurnOop);
            if (opponents >= 2) frac = std::max(frac, kMultiwayRaiseFrac);
            betAmount = potRaiseAmount(frac);
            return RAISE;
        }
        // 2) 单挑强听牌半诈唬加注；面对再加注时频率降为 IP 5% / OOP 0，
        //    避免反加诈唬战。
        if (opponents == 1 && features.strongDraw && equity >= 0.25
            && allowRaise) {
            const double semiProb = (facingRaise
                ? (ip ? 0.05 : 0.0) : (ip ? 0.25 : 0.10)) * bluffFactor;
            if (roll(semiProb)) {
                betAmount = potRaiseAmount(kSemiBluffRaiseFrac);
                return RAISE;
            }
        }
        // 3) 跟注 / 弃牌
        if (realized >= potOdds + callMargin) return CALL;
        return FOLD;
    }

    // 无人下注：价值下注（原始胜率判定，不用实现率）。
    if (equity >= valueThreshold && allowRaise) {
        double fraction = 0.6;
        if (street == 1) {
            if (opponents >= 2) fraction = 2.0 / 3.0;
            else if (features.texture == postflop::kTextureDry) fraction = 1.0 / 3.0;
            else if (features.texture == postflop::kTextureDynamic) fraction = 0.5;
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
        const int bet = potSizedAmount(fraction);
        setBet(info.currentBet + bet);
        return RAISE;
    }

    // 强听牌半诈唬下注（单挑）
    if (street < 3 && features.strongDraw && opponents == 1
        && equity >= 0.25 && allowRaise
        && roll((ip ? 0.55 : 0.35) * bluffFactor)) {
        const int bet = potSizedAmount(0.6);
        setBet(info.currentBet + bet);
        return RAISE;
    }

    // 翻牌持续下注：空气/中等牌按牌面纹理的小频率下注。
    if (street == 1 && info.isPreflopAggressor && allowRaise) {
        double probability = 0.0;
        double fraction = 1.0 / 3.0;
        if (opponents >= 2) {
            probability = equity >= 0.45 ? (ip ? 0.20 : 0.10) : 0.0;
            fraction = 2.0 / 3.0;
        } else if (features.texture == postflop::kTextureDry) {
            fraction = 1.0 / 3.0;
            if (ip) {
                probability = equity >= 0.35 ? 0.45 : 0.12;
            } else {
                probability = equity >= 0.40 ? 0.30 : 0.0;
            }
        } else if (features.texture == postflop::kTextureDynamic) {
            fraction = 0.5;
            probability = equity >= 0.40 ? (ip ? 0.35 : 0.20) : 0.0;
        } else {
            fraction = 2.0 / 3.0;
            probability = equity >= 0.45 ? (ip ? 0.20 : 0.10) : 0.0;
        }
        // 高 fold-to-cbet 对手：提高 c-bet 频率（乘以倍率并设上限）。
        if (foldsToCbet && probability > 0.0) {
            probability = std::min(
                probability * kFoldToCbetBoostFactor, kFoldToCbetProbCap);
        }
        if (probability > 0.0 && roll(probability)) {
            const int bet = potSizedAmount(fraction);
            setBet(info.currentBet + bet);
            return RAISE;
        }
    }

    // 河牌诈唬：频率由理论比例 f/(1+2f) 导出（riverBluffProbability），
    // 选 1/2 底池尺度；仅单挑、低摊牌价值牌（共享 madeRank 判定）。
    if (street == 3 && opponents == 1 && equity < 0.35
        && features.madeRank <= static_cast<int>(ONE_PAIR) && allowRaise) {
        constexpr double kRiverBluffBetFrac = 0.5;
        const bool holdsAce = info.handCards.size() >= 2
            && (static_cast<int>(info.handCards[0].getNum()) == kAceRankValue
                || static_cast<int>(info.handCards[1].getNum()) == kAceRankValue);
        const double probability =
            riverBluffProbability(kRiverBluffBetFrac, ip, holdsAce)
            * bluffFactor;
        if (roll(probability)) {
            const int bet = potSizedAmount(kRiverBluffBetFrac);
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
