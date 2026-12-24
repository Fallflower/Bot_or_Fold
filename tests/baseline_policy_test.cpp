#include "baselineRanges.h"
#include "game.h"

#include <cassert>
#include <cstdint>
#include <random>
#include <utility>
#include <vector>

namespace {

using namespace holdem;

Card<CARDNUM> card(CARDNUM rank, SUIT suit) {
    return Card<CARDNUM>(rank, suit);
}

gameInfo<CARDNUM> baseInfo() {
    gameInfo<CARDNUM> info{};
    info.playerNum = 9;
    info.remainPlayerNum = 8;
    info.stateCode = 0;
    info.pot = 3;
    info.chipsToCall = 2;
    info.playerCommited = 0;
    info.winRate = 50.0;
    info.positionStr = " UTG ";
    info.legalActions = {FOLD, CALL, RAISE};
    info.raiseCount = 0;
    info.minRaise = 4;
    info.maxRaise = 200;
    info.currentBet = 2;
    info.committedThisStreet = 0;
    info.limpers = 0;
    info.nonFoldedPlayers = 9;
    info.playersBehind = 8;
    info.effectiveStack = 200;
    info.effectiveStackBB = 100.0;
    info.spr = 0.0;
    info.inPosition = false;
    info.isPreflopAggressor = false;
    info.preflopAggressorBehind = -1;
    info.facingAllIn = false;
    info.bigBlind = 2;
    info.smallBlind = 1;
    return info;
}

std::pair<ACTION, int> act(BotPlayer<CARDNUM>& bot,
                           const gameInfo<CARDNUM>& info) {
    int amount = 0;
    const ACTION action = bot.makeAction(info, amount);
    return {action, amount};
}

} // namespace

int main() {
    // ---- 范围字符串解析 ----
    {
        const auto pairs = preflop::parseRange("55+");
        assert(pairs.test(preflop::handIndex(3, 3, true)));   // 55
        assert(pairs.test(preflop::handIndex(12, 12, true))); // AA
        assert(!pairs.test(preflop::handIndex(2, 2, true)));  // 44

        const auto aces = preflop::parseRange("A9s+");
        assert(aces.test(preflop::handIndex(12, 7, true)));   // A9s
        assert(aces.test(preflop::handIndex(12, 11, true)));  // AKs
        assert(!aces.test(preflop::handIndex(12, 6, true)));  // A8s
        assert(!aces.test(preflop::handIndex(12, 7, false))); // A9o

        const auto pairRange = preflop::parseRange("JJ-99");
        assert(pairRange.test(preflop::handIndex(9, 9, true)));   // JJ
        assert(pairRange.test(preflop::handIndex(8, 8, true)));   // TT
        assert(pairRange.test(preflop::handIndex(7, 7, true)));   // 99
        assert(!pairRange.test(preflop::handIndex(10, 10, true))); // QQ

        const auto offsuitPlus = preflop::parseRange("K9o+");
        assert(offsuitPlus.test(preflop::handIndex(11, 7, false))); // K9o
        assert(offsuitPlus.test(preflop::handIndex(11, 10, false))); // KQo
        assert(!offsuitPlus.test(preflop::handIndex(11, 10, true)));
    }

    // ---- 所有范围表字符串都能解析且非空 ----
    for (int depth = 0; depth <= 4; ++depth) {
        for (int behind = 0; behind <= 8; ++behind) {
            assert(preflop::openRange(depth, behind).any());
            assert(preflop::isoRange(depth, behind).any());
            assert(preflop::threeBetRange(depth, behind).any());
            assert(preflop::threeBetMixedRange(depth, behind).any());
            assert(preflop::openShoveRange(depth, behind).any());
            assert(preflop::threeBetShoveRange(depth, behind).any());
            assert(preflop::callOpenRange(depth, behind, 8, true).any());
            assert(preflop::callOpenRange(depth, behind, 2, false).any());
        }
        assert(preflop::overlimpRange(depth).any());
        assert(preflop::bbIsoRange(depth).any());
        assert(preflop::fourBetRange(depth).any());
        assert(preflop::callThreeBetRange(depth, true).any());
        assert(preflop::callThreeBetRange(depth, false).any());
        assert(preflop::fourBetShoveRange(depth).any());
        assert(preflop::callFourBetRange(depth, true).any());
        assert(preflop::callFourBetRange(depth, false).any());
        assert(preflop::callShoveRange(depth).any());
        assert(preflop::limpRange(depth).any());
    }

    // ---- 翻前基础决策 ----
    std::mt19937_64 rng(0xBEEFULL);
    BotPlayer<CARDNUM> bot("Bot", 200, rng);

    {
        auto info = baseInfo();
        info.handCards = {card(CARDNUM::ACE, SUIT::SPA),
                          card(CARDNUM::ACE, SUIT::HEA)};
        const auto [action, amount] = act(bot, info);
        assert(action == RAISE);
        assert(amount >= info.minRaise && amount <= info.maxRaise);
    }
    {
        auto info = baseInfo();
        info.handCards = {card(CARDNUM::NUM_7, SUIT::SPA),
                          card(CARDNUM::NUM_2, SUIT::HEA)};
        const auto [action, amount] = act(bot, info);
        (void)amount;
        assert(action == FOLD);
    }
    {
        // 按钮位 76s 在 100BB 范围里
        auto info = baseInfo();
        info.playersBehind = 2;
        info.positionStr = "  D  ";
        info.handCards = {card(CARDNUM::NUM_7, SUIT::SPA),
                          card(CARDNUM::NUM_6, SUIT::SPA)};
        const auto [action, amount] = act(bot, info);
        (void)amount;
        assert(action == RAISE);
    }
    {
        // CO 的 54s 只在 300BB 表里加入
        auto info = baseInfo();
        info.playersBehind = 3;
        info.positionStr = " C O ";
        info.handCards = {card(CARDNUM::NUM_5, SUIT::HEA),
                          card(CARDNUM::NUM_4, SUIT::HEA)};
        info.effectiveStackBB = 100.0;
        assert(act(bot, info).first == FOLD);
        info.effectiveStackBB = 300.0;
        assert(act(bot, info).first == RAISE);
    }
    {
        // 面对 EP 开局：AKo 3bet，KQs 跟注；面对 BTN 开局 KQs 3bet
        auto info = baseInfo();
        info.playersBehind = 2;
        info.positionStr = "  D  ";
        info.inPosition = true;
        info.raiseCount = 1;
        info.chipsToCall = 3;
        info.currentBet = 5;
        info.preflopAggressorBehind = 8;
        info.handCards = {card(CARDNUM::ACE, SUIT::SPA),
                          card(CARDNUM::KING, SUIT::HEA)};
        assert(act(bot, info).first == RAISE);

        info.handCards = {card(CARDNUM::KING, SUIT::SPA),
                          card(CARDNUM::QUEEN, SUIT::SPA)};
        assert(act(bot, info).first == CALL);

        info.preflopAggressorBehind = 2;
        assert(act(bot, info).first == RAISE);

        info.handCards = {card(CARDNUM::NUM_7, SUIT::SPA),
                          card(CARDNUM::NUM_2, SUIT::HEA)};
        assert(act(bot, info).first == FOLD);
    }
    {
        // 大盲免费过牌但 limper 存在：强牌隔离加注，弱牌过牌
        auto info = baseInfo();
        info.playersBehind = 0;
        info.positionStr = " B B ";
        info.chipsToCall = 0;
        info.currentBet = 2;
        info.committedThisStreet = 2;
        info.limpers = 1;
        info.legalActions = {CALL, RAISE};
        info.handCards = {card(CARDNUM::ACE, SUIT::SPA),
                          card(CARDNUM::ACE, SUIT::HEA)};
        assert(act(bot, info).first == RAISE);

        info.handCards = {card(CARDNUM::NUM_7, SUIT::SPA),
                          card(CARDNUM::NUM_2, SUIT::HEA)};
        assert(act(bot, info).first == CALL);
    }
    {
        // <=15BB 短码：按钮位 A5s 全下，72o 弃牌
        auto info = baseInfo();
        info.playersBehind = 2;
        info.positionStr = "  D  ";
        info.effectiveStackBB = 10.0;
        info.maxRaise = 20;
        info.effectiveStack = 20;
        info.handCards = {card(CARDNUM::ACE, SUIT::SPA),
                          card(CARDNUM::NUM_5, SUIT::HEA)};
        const auto [action, amount] = act(bot, info);
        assert(action == RAISE);
        assert(amount == 20);

        info.handCards = {card(CARDNUM::NUM_7, SUIT::SPA),
                          card(CARDNUM::NUM_2, SUIT::HEA)};
        assert(act(bot, info).first == FOLD);
    }

    // ---- 翻前 v4：15-40BB 短码与翻前细节（PLAN 6.1）----
    {
        // 20BB 面对 3bet：A5s 不在 4bet-shove 范围也不在 call-3bet 范围 →
        // 直接弃牌；不再“小额 4bet 后被弃”（若加注必须 maxRaise 全下，见 QQ）。
        auto info = baseInfo();
        info.effectiveStackBB = 20.0;
        info.effectiveStack = 40;
        info.maxRaise = 40;
        info.raiseCount = 2;
        info.chipsToCall = 10;
        info.currentBet = 10;
        info.preflopAggressorBehind = 2; // BTN 3bet
        info.handCards = {card(CARDNUM::ACE, SUIT::SPA),
                          card(CARDNUM::NUM_5, SUIT::SPA)}; // A5s
        assert(act(bot, info).first == FOLD);

        // QQ 在 4bet-shove 范围 → 直接全下（betAmount == maxRaise）。
        info.handCards = {card(CARDNUM::QUEEN, SUIT::SPA),
                          card(CARDNUM::QUEEN, SUIT::HEA)};
        const auto [qqAction, qqAmount] = act(bot, info);
        assert(qqAction == RAISE);
        assert(qqAmount == info.maxRaise);
    }
    {
        // 20BB BTN 开牌使用 40BB 表：J7s 在 kOpen40 BTN 表（J7s+）→ 加注；
        // 100BB BTN 表只有 J8s+，同手牌弃牌。
        auto info = baseInfo();
        info.playersBehind = 2;
        info.positionStr = "  D  ";
        info.handCards = {card(CARDNUM::JACK, SUIT::SPA),
                          card(CARDNUM::NUM_7, SUIT::SPA)}; // J7s
        info.effectiveStackBB = 20.0;
        info.effectiveStack = 40;
        info.maxRaise = 40;
        assert(act(bot, info).first == RAISE);

        info.effectiveStackBB = 100.0;
        info.effectiveStack = 200;
        info.maxRaise = 200;
        assert(act(bot, info).first == FOLD);
    }
    {
        // 15-40BB 开牌尺度比深码小（BTN 基础 2.2BB vs 2.5BB）：KQo 在 20BB
        // 开 4 筹码、100BB 开 5 筹码。
        auto info = baseInfo();
        info.playersBehind = 2;
        info.positionStr = "  D  ";
        info.handCards = {card(CARDNUM::KING, SUIT::SPA),
                          card(CARDNUM::QUEEN, SUIT::HEA)}; // KQo
        info.effectiveStackBB = 20.0;
        info.effectiveStack = 40;
        info.maxRaise = 40;
        const auto [open20, amount20] = act(bot, info);
        assert(open20 == RAISE);
        assert(amount20 == 4);

        info.effectiveStackBB = 100.0;
        info.effectiveStack = 200;
        info.maxRaise = 200;
        const auto [open100, amount100] = act(bot, info);
        assert(open100 == RAISE);
        assert(amount100 == 5);
    }
    {
        // 15-40BB 3bet 尺度：OOP 不再固定 4x。QQ vs BTN 开牌（20BB、OOP）：
        // target = currentBet * 3.0 = 15（旧 4x 会是 20）。
        auto info = baseInfo();
        info.effectiveStackBB = 20.0;
        info.effectiveStack = 40;
        info.maxRaise = 40;
        info.raiseCount = 1;
        info.chipsToCall = 5;
        info.currentBet = 5;
        info.inPosition = false;
        info.preflopAggressorBehind = 2; // BTN 开牌
        info.handCards = {card(CARDNUM::QUEEN, SUIT::SPA),
                          card(CARDNUM::QUEEN, SUIT::HEA)};
        const auto [action, amount] = act(bot, info);
        assert(action == RAISE);
        assert(amount == 15); // 3x，而非 4x(20)

        // commit-aware：加注投入达 maxRaise 的 55% → 直接全下。
        // currentBet=10 → target=30 ≥ 0.55*40=22 → 全下 40，不留尴尬短筹码。
        info.currentBet = 10;
        info.chipsToCall = 10;
        const auto [action2, amount2] = act(bot, info);
        assert(action2 == RAISE);
        assert(amount2 == info.maxRaise);
    }
    {
        // ≤15BB push/fold：EP 与 BTN 开牌全下范围不同——76s 在 EP 弃牌
        // （kShortOpen EP 表无 76s），在 BTN 全下。
        auto info = baseInfo();
        info.effectiveStackBB = 10.0;
        info.effectiveStack = 20;
        info.maxRaise = 20;
        info.handCards = {card(CARDNUM::NUM_7, SUIT::SPA),
                          card(CARDNUM::NUM_6, SUIT::SPA)}; // 76s
        info.playersBehind = 6;
        info.positionStr = " UTG ";
        assert(act(bot, info).first == FOLD);

        info.playersBehind = 2;
        info.positionStr = "  D  ";
        const auto [action, amount] = act(bot, info);
        assert(action == RAISE);
        assert(amount == info.maxRaise); // push/fold：直接全下
    }
    {
        // ≤15BB 面对全下：QQ/AKo 在 re-shove 范围但无法再加注
        // （maxRaise == chipsToCall）→ CALL；72o 范围外且胜率 30% 低于
        // 底池赔率 40%+2% → FOLD。
        auto info = baseInfo();
        info.effectiveStackBB = 10.0;
        info.effectiveStack = 20;
        info.maxRaise = 20;
        info.raiseCount = 1;
        info.chipsToCall = 20;
        info.currentBet = 20;
        info.minRaise = 20;
        info.pot = 30;
        info.facingAllIn = true;
        info.preflopAggressorBehind = 2;
        info.legalActions = {FOLD, CALL};
        info.handCards = {card(CARDNUM::QUEEN, SUIT::SPA),
                          card(CARDNUM::QUEEN, SUIT::HEA)};
        assert(act(bot, info).first == CALL);

        info.handCards = {card(CARDNUM::ACE, SUIT::SPA),
                          card(CARDNUM::KING, SUIT::HEA)};
        assert(act(bot, info).first == CALL); // AKo 同在 re-shove 范围

        info.handCards = {card(CARDNUM::NUM_7, SUIT::SPA),
                          card(CARDNUM::NUM_2, SUIT::HEA)}; // 72o
        info.winRate = 30.0; // 底池赔率 20/50 = 0.40 > 0.30 + 0.02
        assert(act(bot, info).first == FOLD);
    }
    {
        // CO/BTN 单 limper：用 isoRange 加注。65s 在 CO 无 limper 时弃牌
        // （openRange 无 65s），有 limper 时隔离加注（kIsoExtra 含 65s）：
        // (2.5 + 1) * 2 = 7。
        auto info = baseInfo();
        info.playersBehind = 3;
        info.positionStr = " C O ";
        info.handCards = {card(CARDNUM::NUM_6, SUIT::SPA),
                          card(CARDNUM::NUM_5, SUIT::SPA)}; // 65s
        assert(act(bot, info).first == FOLD); // 无 limper：openRange 外

        info.limpers = 1;
        const auto [action, amount] = act(bot, info);
        assert(action == RAISE);
        assert(amount == 7);

        // BTN 98s 有 limper 时同样加注（98s 在 openRange 内）。
        info.playersBehind = 2;
        info.positionStr = "  D  ";
        info.handCards = {card(CARDNUM::NUM_9, SUIT::SPA),
                          card(CARDNUM::NUM_8, SUIT::SPA)}; // 98s
        const auto [btnAction, btnAmount] = act(bot, info);
        assert(btnAction == RAISE);
        assert(btnAmount == 7);
    }
    {
        // BB 防守使用专属底池赔率表 kCallOpenBB，与普通 OOP 位置分流：
        // 76s 在 BB 面对 EP 开牌跟注，同手牌 CO（OOP 非 BB）弃牌。
        auto info = baseInfo();
        info.playersBehind = 0;
        info.positionStr = " B B ";
        info.raiseCount = 1;
        info.chipsToCall = 3;
        info.currentBet = 5;
        info.committedThisStreet = 2;
        info.preflopAggressorBehind = 6; // EP 开牌
        info.handCards = {card(CARDNUM::NUM_7, SUIT::SPA),
                          card(CARDNUM::NUM_6, SUIT::SPA)}; // 76s
        assert(act(bot, info).first == CALL);

        info.playersBehind = 3;
        info.positionStr = " C O ";
        assert(act(bot, info).first == FOLD);
    }
    {
        // 注：overlimpRange 当前被 isoRange（= openRange ∪ kIsoExtra）在全部
        // depth 与 behind(1..3) 下包含，“单 limper overlimp”分支在现有表
        // 下不可达。此断言锁定该包含关系；若未来调整范围表使 overlimp 真正
        // 生效，需同步更新本断言与对应行为测试。
        for (int depth = 1; depth <= 4; ++depth) {
            for (int behind = 1; behind <= 3; ++behind) {
                assert((preflop::overlimpRange(depth)
                        & ~preflop::isoRange(depth, behind)).none());
            }
        }
    }

    // ---- 翻后：价值加注 / 赔率跟注 / 弃牌 ----
    {
        auto info = baseInfo();
        info.stateCode = 1;
        info.positionStr = " C O ";
        info.inPosition = true;
        info.nonFoldedPlayers = 2;
        info.pot = 10;
        info.chipsToCall = 3;
        info.currentBet = 3;
        info.committedThisStreet = 0;
        info.minRaise = 10;
        info.maxRaise = 194;
        info.effectiveStack = 194;
        info.spr = 19.4;
        info.legalActions = {FOLD, CALL, RAISE};
        info.handCards = {card(CARDNUM::ACE, SUIT::SPA),
                          card(CARDNUM::KING, SUIT::HEA)};
        info.handType.rank = HIGH_CARD;

        info.winRate = 80.0;
        assert(act(bot, info).first == RAISE);

        info.winRate = 45.0; // realized = 0.45*0.88 = 0.396 > odds 0.231
        assert(act(bot, info).first == CALL);

        info.winRate = 10.0; // realized = 0.088 < 0.231
        assert(act(bot, info).first == FOLD);
    }
    {
        // 河牌无人下注，强牌价值下注
        auto info = baseInfo();
        info.stateCode = 3;
        info.positionStr = " C O ";
        info.inPosition = true;
        info.nonFoldedPlayers = 2;
        info.pot = 10;
        info.chipsToCall = 0;
        info.currentBet = 0;
        info.committedThisStreet = 0;
        info.minRaise = 2;
        info.maxRaise = 194;
        info.legalActions = {CALL, RAISE};
        info.handCards = {card(CARDNUM::ACE, SUIT::SPA),
                          card(CARDNUM::ACE, SUIT::HEA)};
        info.handType.rank = THREE_OF_A_KIND;
        info.winRate = 90.0;
        const auto [action, amount] = act(bot, info);
        assert(action == RAISE);
        assert(amount > 0);
    }
    {
        // 面对全下：即使胜率很高且仍有加注空间，也只允许 CALL/FOLD，绝不 RAISE。
        auto info = baseInfo();
        info.stateCode = 2;
        info.pot = 100;
        info.chipsToCall = 80;
        info.currentBet = 80;
        info.minRaise = 80;
        info.maxRaise = 120; // 仍有加注空间：若策略层误加注 legalize 不会拦截
        info.effectiveStack = 120;
        info.facingAllIn = true;
        info.legalActions = {FOLD, CALL, RAISE};
        info.handCards = {card(CARDNUM::ACE, SUIT::SPA),
                          card(CARDNUM::KING, SUIT::HEA)};
        info.winRate = 95.0;
        assert(act(bot, info).first != RAISE);
    }
    {
        // 面对再加注（raiseCount>=2）：同手牌比 raiseCount==1 更少加注。
        auto info = baseInfo();
        info.stateCode = 1;
        info.inPosition = true;
        info.nonFoldedPlayers = 2;
        info.pot = 20;
        info.chipsToCall = 10;
        info.currentBet = 10;
        info.minRaise = 10;
        info.maxRaise = 194;
        info.effectiveStack = 194;
        info.legalActions = {FOLD, CALL, RAISE};
        info.handCards = {card(CARDNUM::KING, SUIT::SPA),
                          card(CARDNUM::QUEEN, SUIT::HEA)};
        // flop 单挑阈值 0.60：首注 margin 0.07 → 0.67 <= 0.68 加注；
        // 再加注 margin 0.10 → 0.70 > 0.68 不加注，转跟注。
        info.winRate = 68.0;

        info.raiseCount = 1;
        assert(act(bot, info).first == RAISE);

        info.raiseCount = 2;
        // realized = 0.68*0.88 = 0.598 >= potOdds 0.333 + margin 0.03 → CALL
        assert(act(bot, info).first == CALL);
    }
    {
        // 加注额度约为底池比例：toCall + fraction*(pot+toCall)；小筹码转全下。
        auto info = baseInfo();
        info.stateCode = 1;
        info.inPosition = true;
        info.nonFoldedPlayers = 2;
        info.pot = 20;
        info.chipsToCall = 10;
        info.currentBet = 10;
        info.minRaise = 10;
        info.maxRaise = 194;
        info.effectiveStack = 194;
        info.legalActions = {FOLD, CALL, RAISE};
        info.handCards = {card(CARDNUM::ACE, SUIT::SPA),
                          card(CARDNUM::ACE, SUIT::HEA)};
        info.winRate = 90.0;
        const auto [action, amount] = act(bot, info);
        assert(action == RAISE);
        // flop IP 价值加注 fraction=0.65：10 + round(0.65*30) = 30（±1 容差）
        assert(amount >= 29 && amount <= 31);

        // 短筹码：加注投入达剩余筹码 55% → 直接全下。
        info.maxRaise = 40;
        info.effectiveStack = 40;
        const auto [action2, amount2] = act(bot, info);
        assert(action2 == RAISE);
        assert(amount2 == 40);
    }
    {
        // 翻牌无下注、翻前攻击者干面 C-bet：触发时尺度为 1/3 底池。
        auto info = baseInfo();
        info.stateCode = 1;
        info.inPosition = true;
        info.nonFoldedPlayers = 2;
        info.isPreflopAggressor = true;
        info.pot = 30;
        info.chipsToCall = 0;
        info.currentBet = 0;
        info.committedThisStreet = 0;
        info.minRaise = 2;
        info.maxRaise = 194;
        info.legalActions = {CALL, RAISE};
        info.handCards = {card(CARDNUM::NUM_7, SUIT::SPA),
                          card(CARDNUM::NUM_6, SUIT::SPA)};
        info.winRate = 40.0; // < 0.60 不走价值下注；干面 IP C-bet 概率 0.45
        // 干面：K-7-2 彩虹（无连张、无两同花）
        info.publicCards = {card(CARDNUM::KING, SUIT::HEA),
                            card(CARDNUM::NUM_7, SUIT::DIA),
                            card(CARDNUM::NUM_2, SUIT::CLU)};
        bool raised = false;
        for (int i = 0; i < 60 && !raised; ++i) {
            const auto [action, amount] = act(bot, info);
            if (action == RAISE) {
                raised = true;
                // dry 单挑 fraction=1/3：round(30/3)=10（±1 容差）
                assert(amount >= 9 && amount <= 11);
            } else {
                assert(action == CALL); // 过牌
            }
        }
        assert(raised); // 0.45 频率下 60 次不触发的概率可忽略
    }

    // ---- 范围加权胜率入口 ----
    {
        TableRules rules;
        rules.initialChips = 200;
        std::vector<SeatSpec> seats = {
            {"A", 200, SeatKind::RemoteHuman},
            {"B", 200, SeatKind::RemoteHuman},
            {"C", 200, SeatKind::RemoteHuman},
        };
        Game<CARDNUM> game(rules, seats, 0, 0xABCDEFULL, -1);
        const gameInfo<CARDNUM> before = game.currentDecision();
        assert(before.winRate >= 0.0 && before.winRate <= 100.0);
        assert(before.effectiveStackBB > 0.0);
        assert(before.playersBehind >= 0);
        assert(!before.legalActions.empty());

        game.submitAction({RAISE, 5});
        const gameInfo<CARDNUM> after = game.currentDecision();
        assert(after.winRate >= 0.0 && after.winRate <= 100.0);
    }

    return 0;
}
