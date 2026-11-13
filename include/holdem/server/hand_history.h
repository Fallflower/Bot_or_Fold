#ifndef HOLDEM_SERVER_HAND_HISTORY_H
#define HOLDEM_SERVER_HAND_HISTORY_H

#include "gameConfig.h"
#include "gameState.h"
#include "holdem/server/types.h"
#include "player.h"

#include <cstdint>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

namespace holdem::server {

// 一手牌中的一个动作。street/pot 记录动作发生前的公共状态。
struct HandActionRecord {
    int seat = -1;
    int street = 0;
    int pot = 0;
    ACTION action = FOLD;
    int amount = 0;
};

// 一手牌的完整复盘数据：配置、种子、行动序列与结算结果。
struct HandHistoryEntry {
    std::string roomCode;
    std::uint64_t handId = 0;
    std::uint64_t seed = 0;
    GameMode mode = GameMode::Standard;
    int dealerIndex = 0;
    std::vector<SeatSpec> seats;
    std::vector<PlayerId> playerIds;
    std::vector<HandActionRecord> actions;
    RoundResult result;
    std::vector<int> finalChips;
};

// 线程安全的 JSONL 写入器。多个房间可能同时结算，因此写文件必须串行化。
class HandHistory {
public:
    explicit HandHistory(std::string path);
    ~HandHistory();

    HandHistory(const HandHistory&) = delete;
    HandHistory& operator=(const HandHistory&) = delete;

    bool enabled() const { return enabled_; }
    const std::string& path() const { return path_; }
    void record(const HandHistoryEntry& entry);

private:
    std::string path_;
    bool enabled_ = false;
    std::mutex mutex_;
    std::ofstream out_;
};

} // namespace holdem::server

#endif
