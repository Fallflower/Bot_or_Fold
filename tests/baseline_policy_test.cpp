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
