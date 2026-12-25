// OpponentProfile（Phase 6 / P2-2）回归与调整测试。
//
// 中性画像（全 0）必须完全不改变基线行为；三项调整仅在对应统计超过阈值时
// 触发：
//   1. 高侵略性      -> 降低价值下注阈值 / 调高跟注保证金；
//   2. 高 fold-to-cbet -> 提高 c-bet 频率；
//   3. 跟注站（高 VPIP + 低 PFR）-> 降低诈唬频率。
#include "game.h"

#include <cassert>
#include <cstdint>
#include <random>
#include <utility>
#include <vector>

namespace {

Card<CARDNUM> card(CARDNUM rank, SUIT suit) {
    return Card<CARDNUM>(rank, suit);
}

// 翻后决策基础信息：翻牌、单挑、无人下注（toCall=0）、可加注。
gameInfo<CARDNUM> postInfo() {
    gameInfo<CARDNUM> info{};
    info.playerNum = 2;
    info.remainPlayerNum = 2;
    info.stateCode = 1;          // flop
    info.pot = 10;
    info.chipsToCall = 0;
    info.playerCommited = 0;
    info.winRate = 50.0;
    info.positionStr = "  D  ";
    info.legalActions = {FOLD, CALL, RAISE};
    info.raiseCount = 1;
    info.minRaise = 4;
    info.maxRaise = 200;
    info.currentBet = 0;
    info.committedThisStreet = 0;
    info.limpers = 0;
    info.nonFoldedPlayers = 2;   // opponents = 1
    info.playersBehind = 0;
    info.effectiveStack = 200;
    info.effectiveStackBB = 100.0;
    info.spr = 5.0;
    info.inPosition = true;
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

// 无听牌手牌：Q♥Q♣ on A♠K♦2♣（无同花/顺子听牌）。
void setNoDrawHand(gameInfo<CARDNUM>& info) {
    info.handCards = {card(CARDNUM::QUEEN, SUIT::HEA),
                      card(CARDNUM::QUEEN, SUIT::CLU)};
    info.publicCards = {card(CARDNUM::ACE, SUIT::SPA),
                        card(CARDNUM::KING, SUIT::DIA),
                        card(CARDNUM::NUM_2, SUIT::CLU)};
}

} // namespace

int main() {
    // ---- 中性画像默认值 ----
    {
        gameInfo<CARDNUM> info{};
        assert(info.opponentProfile.vpip == 0.0);
        assert(info.opponentProfile.pfr == 0.0);
        assert(info.opponentProfile.aggression == 0.0);
        assert(info.opponentProfile.foldToCbet == 0.0);
    }

    // ---- 1. 高侵略性：降低价值下注阈值（翻牌单挑、无人下注）----
    // equity=0.57 低于基线阈值 0.60（过牌），侵略性画像将其降到 0.55 后
    // 触发价值加注。
    {
        auto info = postInfo();
        setNoDrawHand(info);
        info.winRate = 57.0;
        std::mt19937_64 rng(0xBEEFULL);
        BotPlayer<CARDNUM> bot("Bot", 200, rng);
        assert(act(bot, info).first == CALL);          // 中性：过牌

        info.opponentProfile.aggression = 0.70;        // 高侵略性
        assert(act(bot, info).first == RAISE);         // 价值加注
    }

    // ---- 2. 高侵略性：调高跟注保证金（翻牌单挑、面对下注）----
    // equity=0.41、OOP、面对 4 筹码下注：中性跟注，侵略性画像调高跟注保证
    // 金 0.03 后弃牌。
    {
        auto info = postInfo();
        setNoDrawHand(info);
        info.chipsToCall = 4;
        info.inPosition = false;
        info.raiseCount = 1;
        info.winRate = 41.0;
        std::mt19937_64 rng(0xBEEFULL);
        BotPlayer<CARDNUM> bot("Bot", 200, rng);
        assert(act(bot, info).first == CALL);          // 中性：跟注

        info.opponentProfile.aggression = 0.70;
        assert(act(bot, info).first == FOLD);          // 侵略性：弃牌
    }

    // ---- 3. 高 fold-to-cbet：提高 c-bet 频率（统计）----
    // 翻牌、翻前攻击者、单挑、IP、equity=0.50（低于价值阈值，落入 c-bet
    // 分支）。同种子下 boosted 画像的 c-bet 概率更高，加注数严格更多。
    {
        auto makeCbetInfo = []() {
            auto info = postInfo();
            info.handCards = {card(CARDNUM::KING, SUIT::HEA),
                              card(CARDNUM::NUM_9, SUIT::CLU)};
            info.publicCards = {card(CARDNUM::ACE, SUIT::SPA),
                                card(CARDNUM::NUM_7, SUIT::DIA),
                                card(CARDNUM::NUM_2, SUIT::CLU)};
            info.winRate = 50.0;
            info.isPreflopAggressor = true;
            info.inPosition = true;
            return info;
        };
        int neutralRaises = 0;
        int boostedRaises = 0;
        constexpr int kTrials = 400;
        for (int t = 0; t < kTrials; ++t) {
            {
                std::mt19937_64 rng(static_cast<std::uint64_t>(t));
                BotPlayer<CARDNUM> bot("Bot", 200, rng);
                if (act(bot, makeCbetInfo()).first == RAISE) ++neutralRaises;
            }
            {
                std::mt19937_64 rng(static_cast<std::uint64_t>(t));
                BotPlayer<CARDNUM> bot("Bot", 200, rng);
                auto info = makeCbetInfo();
                info.opponentProfile.foldToCbet = 0.70;
                if (act(bot, info).first == RAISE) ++boostedRaises;
            }
        }
        assert(boostedRaises > neutralRaises);
    }

    // ---- 4. 跟注站：降低诈唬频率（统计 + 等价）----
    // 河牌单挑、equity=0.30、无对（madeRank=HIGH_CARD），落入河牌诈唬分支。
    // 跟注站（高 VPIP + 低 PFR）诈唬频率减半；高 VPIP 但高 PFR 不是跟注站，
    // 行为与中性完全一致（同种子逐手相同）。
    {
        auto makeRiverInfo = []() {
            auto info = postInfo();
            info.stateCode = 3;   // river
            info.handCards = {card(CARDNUM::NUM_9, SUIT::HEA),
                              card(CARDNUM::NUM_4, SUIT::CLU)};
            info.publicCards = {card(CARDNUM::ACE, SUIT::SPA),
                                card(CARDNUM::KING, SUIT::DIA),
                                card(CARDNUM::NUM_7, SUIT::CLU),
                                card(CARDNUM::NUM_2, SUIT::HEA),
                                card(CARDNUM::NUM_3, SUIT::SPA)};
            info.winRate = 30.0;
            info.inPosition = true;
            return info;
        };
        int neutralRaises = 0;
        int stationRaises = 0;
        int nonStationRaises = 0;
        constexpr int kTrials = 400;
        for (int t = 0; t < kTrials; ++t) {
            const auto seed = static_cast<std::uint64_t>(t);
            {
                std::mt19937_64 rng(seed);
                BotPlayer<CARDNUM> bot("Bot", 200, rng);
                if (act(bot, makeRiverInfo()).first == RAISE) ++neutralRaises;
            }
            {
                std::mt19937_64 rng(seed);
                BotPlayer<CARDNUM> bot("Bot", 200, rng);
                auto info = makeRiverInfo();
                info.opponentProfile.vpip = 0.70;
                info.opponentProfile.pfr = 0.10;   // 跟注站
                if (act(bot, info).first == RAISE) ++stationRaises;
            }
            {
                std::mt19937_64 rng(seed);
                BotPlayer<CARDNUM> bot("Bot", 200, rng);
                auto info = makeRiverInfo();
                info.opponentProfile.vpip = 0.70;
                info.opponentProfile.pfr = 0.30;   // 非跟注站
                if (act(bot, info).first == RAISE) ++nonStationRaises;
            }
        }
        assert(stationRaises < neutralRaises);
        assert(nonStationRaises == neutralRaises); // 高 PFR 不降频
    }

    // ---- 5. Game 注入路径：setOpponentProfile -> currentDecision ----
    {
        TableRules rules;
        std::vector<SeatSpec> seats = {
            {"A", 200, SeatKind::Bot},
            {"B", 200, SeatKind::Bot},
        };
        Game<CARDNUM> game(rules, seats, 0, 0x1234ULL, -1);
        OpponentProfile p;
        p.vpip = 0.42;
        p.pfr = 0.31;
        p.aggression = 0.77;
        p.foldToCbet = 0.66;
        game.setOpponentProfile(p);
        assert(game.opponentProfile().aggression == 0.77);
        const auto info = game.currentDecision();
        assert(info.opponentProfile.vpip == 0.42);
        assert(info.opponentProfile.pfr == 0.31);
        assert(info.opponentProfile.aggression == 0.77);
        assert(info.opponentProfile.foldToCbet == 0.66);
    }

    return 0;
}
