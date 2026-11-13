#ifndef HOLDEM_SERVER_TABLE_H
#define HOLDEM_SERVER_TABLE_H

#include "gameConfig.h"
#include "holdem/protocol/messages.h"
#include "holdem/server/hand_history.h"
#include "holdem/server/types.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

class IGameSession;

namespace holdem::server {

class HandHistory;

struct TableConfig {
    std::string roomCode;
    GameMode mode = GameMode::Standard;
    TableRules rules;
    std::vector<SeatSpec> seats;      // 紧凑座位，索引即 Game 座位
    std::vector<PlayerId> playerIds;  // 与 seats 对齐；Bot 也使用保留 ID
    int dealerIndex = 0;
    std::uint64_t handId = 0;
    std::uint64_t seed = 0;
    std::chrono::milliseconds actionTimeout{30000};
    std::chrono::milliseconds botActionDelay{600};
    int nextHandInMs = 5000;
    std::shared_ptr<HandHistory> history;
};

struct TableResult {
    RoundResult result;
    std::vector<PlayerId> playerIds;
    std::vector<int> chips;
};

// 一手牌的权威执行器。TableActor 本身不持有线程；Room/Server 的调度线程
// 调用 tick()，所有 Game 访问都由调用方的房间锁串行化。
class TableActor {
public:
    using SendFn = std::function<void(PlayerId, const protocol::Envelope&)>;
    using SettledFn = std::function<void(const TableResult&)>;

    TableActor(TableConfig config, SendFn send, SettledFn onSettled);
    ~TableActor();

    TableActor(const TableActor&) = delete;
    TableActor& operator=(const TableActor&) = delete;

    // 创建 Game 并发送初始 table_view。配置非法时抛 ProtocolError。
    void start(TimePoint now);

    // 处理 Bot 延迟、人类行动超时。
    void tick(TimePoint now);

    // 非法动作抛 ProtocolError；成功时发送 action_ack 和新的 table_view。
    void submitAction(PlayerId playerId, std::uint64_t handId,
                      std::uint64_t turnSeq, ACTION action,
                      int amount, const std::string& requestId,
                      TimePoint now);

    bool isInHand() const { return inHand_; }
    bool isSettled() const { return settled_; }
    std::uint64_t handId() const { return config_.handId; }
    std::uint64_t tableSeq() const { return tableSeq_; }
    std::uint64_t turnSeq() const { return turnSeq_; }

    // 断线重连时按玩家身份获取个人化视图。
    std::optional<protocol::TableView> tableViewFor(PlayerId playerId) const;

private:
    int seatForPlayer(PlayerId playerId) const;
    void applyStateChange(TimePoint now);
    void settleHand();
    void setTimers(TimePoint now);
    protocol::TableView makeView(int seat) const;
    void broadcast(TimePoint now);
    void sendEnvelope(PlayerId playerId, protocol::Envelope envelope);
    static std::string ackKey(PlayerId playerId,
                              const std::string& requestId);
    void rememberAck(PlayerId playerId, const std::string& requestId,
                     const protocol::ActionAck& ack);
    void sendAck(PlayerId playerId, const std::string& requestId,
                 const protocol::ActionAck& ack);
    void recordAction(int seat, int street, int pot, ACTION action, int amount);

    TableConfig config_;
    SendFn send_;
    SettledFn onSettled_;
    std::unique_ptr<IGameSession> session_;

    bool inHand_ = false;
    bool settled_ = false;
    int activeSeat_ = -1;
    std::uint64_t tableSeq_ = 0;
    std::uint64_t turnSeq_ = 0;
    TimePoint latestNow_{};
    TimePoint actionDeadline_ = TimePoint::max();
    TimePoint botActionAt_ = TimePoint::max();
    RoundResult settledResult_;
    std::vector<HandActionRecord> actionHistory_;

    std::unordered_map<std::string, protocol::ActionAck> recentAcks_;
    std::deque<std::string> ackOrder_;
};

} // namespace holdem::server

#endif
