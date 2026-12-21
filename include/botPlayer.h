#ifndef __BOT_PLAYER_H__
#define __BOT_PLAYER_H__

#include "player.h"
#include <random>

enum HandTier {
    TIER_PREMIUM = 4,
    TIER_STRONG  = 3,
    TIER_PLAYABLE = 2,
    TIER_MARGINAL = 1,
    TIER_TRASH   = 0
};

template<typename NumT = CARDNUM>
class BotPlayer : public Player<NumT> {
public:
    BotPlayer(const std::string &name, int startingChips)
        : Player<NumT>(name, startingChips),
          ownedRng_(std::random_device{}()), rng_(&ownedRng_) {}

    // 牌局应当注入自己的随机源，避免多桌并发共享全局 RNG。
    BotPlayer(const std::string &name, int startingChips, std::mt19937_64& rng)
        : Player<NumT>(name, startingChips), rng_(&rng) {}

    // Bot 持有指向自身或外部 RNG 的指针，复制/移动会造成悬垂关联。
    BotPlayer(const BotPlayer&) = delete;
    BotPlayer& operator=(const BotPlayer&) = delete;
    BotPlayer(BotPlayer&&) = delete;
    BotPlayer& operator=(BotPlayer&&) = delete;

    ACTION makeAction(const gameInfo<NumT>& info, int &betAmount) override;

private:
    int pct();
    int calcPreflopScore(const gameInfo<NumT>& info) const;
    HandTier getTier(int score) const;

    // 标准牌基线策略：翻前查表范围 + 范围加权胜率/底池赔率翻后决策。
    ACTION standardAction(const gameInfo<NumT>& info, int &betAmount);
    ACTION standardPreflop(const gameInfo<NumT>& info, int &betAmount);
    ACTION standardPostflop(const gameInfo<NumT>& info, int &betAmount);
    ACTION legalize(const gameInfo<NumT>& info, ACTION action,
                    int &betAmount) const;
    int depthBucket(const gameInfo<NumT>& info) const;
    int playersBehind(const gameInfo<NumT>& info) const;
    int handClass(const gameInfo<NumT>& info) const;

    // 以下旧决策树仅保留给短牌（Short Deck），标准牌已切换到基线策略。
    ACTION actPreflop(const gameInfo<NumT>& info, int &betAmount, bool mw);
    ACTION actFlop(const gameInfo<NumT>& info, int &betAmount, bool mw);
    ACTION actTurn(const gameInfo<NumT>& info, int &betAmount, bool mw);
    ACTION actRiver(const gameInfo<NumT>& info, int &betAmount, bool mw);

    std::mt19937_64 ownedRng_;
    std::mt19937_64* rng_ = nullptr;
};

#endif
