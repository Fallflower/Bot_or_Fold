#include "botPlayer.h"

#include <cassert>
#include <random>
#include <type_traits>

static_assert(!std::is_copy_constructible_v<BotPlayer<CARDNUM>>);
static_assert(!std::is_move_constructible_v<BotPlayer<CARDNUM>>);

int main() {
    std::mt19937_64 rng(0x123456789ULL);
    BotPlayer<CARDNUM> bot("Bot", 100000000, rng);
    gameInfo<CARDNUM> info{};
    info.playerNum = 2;
    info.remainPlayerNum = 2;
    info.stateCode = 1;
    info.pot = 30000000;
    info.chipsToCall = 30000000;
    info.playerCommited = 30000000;
    info.winRate = 35.0;
    info.positionStr = " C O ";
    info.legalActions = {FOLD, CALL, RAISE};
    int amount = 0;
    const ACTION action = bot.makeAction(info, amount);
    assert(action == FOLD || action == CALL || action == RAISE);
    assert(amount >= 0);
    return 0;
}
