#ifndef HOLDEM_CLIENT_REMOTE_SESSION_H
#define HOLDEM_CLIENT_REMOTE_SESSION_H

#include "gameFrontend.h"
#include "holdem/client/connection.h"
#include "holdem/protocol/messages.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace holdem::client {

enum class SessionPhase {
    Disconnected,
    Connecting,
    Lobby,
    InRoom,
    InHand,
    Reconnecting
};

struct RemoteView {
    SessionPhase phase = SessionPhase::Disconnected;
    std::uint64_t playerId = 0;
    std::string playerName;
    std::string sessionToken;
    std::string roomCode;
    std::optional<protocol::RoomState> room;
    std::optional<protocol::TableView> table;
    std::optional<protocol::HandResult> handResult;
    std::optional<protocol::ActionAck> lastAck;
    std::optional<protocol::ErrorResponse> lastError;
    std::optional<protocol::Pong> lastPong;
    std::uint64_t generation = 0;
};

// 在线会话：负责网络收发、会话令牌、房间/牌桌状态缓存和重连。
// 同时实现 IGameFrontend，供后续 GUI 以统一接口接入。
class RemoteSession final : public IGameFrontend {
public:
    RemoteSession();
    ~RemoteSession() override;

    RemoteSession(const RemoteSession&) = delete;
    RemoteSession& operator=(const RemoteSession&) = delete;

    bool connect(const std::string& host, std::uint16_t port,
                 std::string* error = nullptr);
    // 测试入口：注入任意 IClientConnection；会立即 start()。
    void attach(std::unique_ptr<IClientConnection> connection);
    void close();

    bool sendHello(const std::string& nickname);
    bool sendResume(const std::string& token);
    bool createRoom(const protocol::RoomConfig& config);
    bool joinRoom(const std::string& roomCode);
    bool sit(int seat);
    bool stand();
    bool setReady(bool ready);
    bool startGame();
    bool rebuy();
    bool submitAction(ACTION action, int amount);
    bool nextHand();
    bool ping();

    RemoteView snapshot() const;
    // 单调递增的本地状态版本号；用于“渲染后等待”避免漏掉更新。
    std::uint64_t generation() const;
    // 等待任意状态/消息变化；超时返回 false。
    bool waitForChange(std::chrono::milliseconds timeout);
    // 当前操作倒计时（毫秒）与剩余比例；没有行动截止时间时返回 0/-1。
    int remainingActionMs() const;
    float actionTimeFraction() const;

    // IGameFrontend
    bool startGame(const GameConfig& config) override;
    bool submitHumanAction(const ActionCommand& command) override;
    bool advanceBot() override;
    bool settleRound() override;
    bool nextRound() override;
    void returnToSetup() override;
    void dismissError() override;
    ControllerView view() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace holdem::client

#endif
