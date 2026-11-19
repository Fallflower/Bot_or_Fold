#ifndef HOLDEM_SERVER_TYPES_H
#define HOLDEM_SERVER_TYPES_H

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>

namespace holdem::server {

class HandHistory;

using PlayerId = std::uint64_t;
using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;
using NowFn = std::function<TimePoint()>;

inline constexpr PlayerId kNoPlayer = 0;
// Bot 使用高位保留 ID，避免和真实玩家 ID 冲突。
inline constexpr PlayerId kBotIdBase = 1ULL << 63;

inline TimePoint defaultNow() {
    return Clock::now();
}

struct RoomOptions {
    // 未准备玩家换座：每次成功入座/换座后 1s 内不可再次换座。
    std::chrono::milliseconds seatSwitchCooldown{1000};
    // 准备后 1s 内不可取消准备。
    std::chrono::milliseconds readyCancelCooldown{1000};
    // 取消准备后 2s 内不可再次准备。
    std::chrono::milliseconds reReadyCooldown{2000};
    std::chrono::milliseconds actionTimeout{30000};
    std::chrono::milliseconds nextHandDelay{5000};
    std::chrono::milliseconds botActionDelay{600};
    std::chrono::milliseconds reconnectGrace{60000};
    // 每手牌的随机种子 = seedBase + handNumber。
    std::uint64_t seedBase = 0;
    // 一张桌子的筹码总量上限（跨手积累、Bot 补码、真人重买都会检查）。
    std::int64_t maxTableChips = 2000000000LL;
    // 为 null 时关闭 HandHistory。
    std::shared_ptr<HandHistory> history;
};

} // namespace holdem::server

#endif
