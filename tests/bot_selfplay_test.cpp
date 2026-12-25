// 全 Bot 自对弈冒烟测试（PLAN 6.2 / Phase 6）：固定种子跑 N 手全 Bot 牌局，
// 验证合法动作（advanceBot 内部 legalize + submitAction 不抛异常）、筹码守恒、
// 边池/摊牌结算不崩、无死循环。
//
// 默认 CI 短跑 100 手；设置环境变量 HOLDEM_SELFPLAY_HANDS 可开启长跑。
// 输出手数、动作数与耗时，作为回归/调参依据。
#include "game.h"

#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

constexpr int kPlayerCount = 5;
constexpr int kStartingChips = 200;
constexpr std::uint64_t kSeed = 0x5EEDULL;
constexpr int kActionGuard = 4096;  // 单手动作上限，防死循环

std::vector<SeatSpec> botSeats() {
    std::vector<SeatSpec> seats;
    for (int i = 0; i < kPlayerCount; ++i) {
        seats.push_back({"Bot" + std::to_string(i + 1),
                         kStartingChips, SeatKind::Bot});
    }
    return seats;
}

// 单手内系统总筹码 = 各家剩余筹码 + 底池（已投入筹码）。
// CALL/RAISE 都是 stack -> pot 的转移，故该值在一手内不变（top-up 发生在
// nextRound，已在捕获基线之前完成）。
int totalChips(const Game<CARDNUM>& game) {
    int sum = game.getPot();
    for (const auto& p : game.snapshot().players) {
        sum += p.chips;
    }
    return sum;
}

} // namespace

int main() {
    const char* envHands = std::getenv("HOLDEM_SELFPLAY_HANDS");
    int hands = envHands ? std::atoi(envHands) : 100;
    if (hands <= 0) hands = 100;

    TableRules rules;
    rules.initialChips = kStartingChips;
    rules.topUpBotsEachHand = true;  // Bot 补码，保证多手可连续进行

    Game<CARDNUM> game(rules, botSeats(), 0, kSeed, -1);

    const auto start = std::chrono::steady_clock::now();
    long long totalActions = 0;
    for (int hand = 0; hand < hands; ++hand) {
        const int expected = totalChips(game);
        int guard = 0;
        while (!game.isEnd()) {
            assert(game.isBotTurn());  // 全 Bot 桌：任何时刻都是 Bot 行动
            game.advanceBot();         // 非法动作会被 legalize/submitAction 拦截
            // 筹码守恒：一手内 stack + pot 不变。
            assert(totalChips(game) == expected);
            ++totalActions;
            if (++guard > kActionGuard) {
                assert(!"selfplay stuck: exceeded action guard");
            }
        }
        // 边池/摊牌结算不应崩溃。
        const RoundResult result = game.settleRound();
        assert(result.settled);
        game.nextRound();
    }
    const auto elapsed = std::chrono::steady_clock::now() - start;

    std::cout << "selfplay: " << hands << " hands, " << totalActions
              << " actions, "
              << std::chrono::duration<double>(elapsed).count() << "s"
              << std::endl;
    return 0;
}
