#ifndef HOLDEM_AGENT_AGENT_SESSION_H
#define HOLDEM_AGENT_AGENT_SESSION_H

#include "gameConfig.h"
#include "holdem/client/remote_session.h"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace holdem::agent {

using json = nlohmann::json;

// 无头 Agent 会话配置。连接后由 AgentSession 自动处理入座、准备、
// 重新买入、房主开局与断线重连，模型只需关心“轮到我时做什么”。
struct ConnectOptions {
    std::string host = "127.0.0.1";
    std::uint16_t port = 7777;
    std::string name = "Agent";

    // 二选一：加入已有房间，或创建新房间；都为空时只完成握手。
    std::string roomCode;
    bool create = false;

    // create 为 true 时使用。
    GameMode mode = GameMode::Standard;
    int maxSeats = 2;
    int startingChips = 200;
    bool fillWithBots = false;

    // 首选座位；-1 表示自动选择最小空座。
    int seat = -1;

    bool autoSeat = true;
    bool autoReady = true;
    bool autoRebuy = true;
    // 仅当自己是房主且所有真人都已准备时自动发 start_game。
    bool autoStart = true;
};

// 面向 LLM Agent 的在线牌局会话。内部复用 RemoteSession 的协议、
// 会话令牌与重连能力，并在其上维护：
//   - 精简后的决策视图（state）
//   - 事件等待（wait / act 的 ACK 与错误处理）
//   - 按桌序增量重建的本手行动记录
class AgentSession {
public:
    AgentSession();
    ~AgentSession();

    AgentSession(const AgentSession&) = delete;
    AgentSession& operator=(const AgentSession&) = delete;

    // 建立连接、握手，并按需建房/入房；等待自动入座与准备完成。
    // 返回 {"ok": true, "state": {...}} 或 {"ok": false, "error": {...}, "state": {...}}。
    json connect(const ConnectOptions& options);

    json disconnect();

    // 当前精简视图。不会触发网络等待。
    json state();

    // 阻塞等待：轮到自己、新的一手结算、错误、断线或超时。
    // event: my_turn | hand_result | error | disconnected | timeout
    json wait(int timeoutMs);

    // 提交行动。action: fold | call | check | raise | all_in。
    // raise 时二选一：
    //   amount   = 本次动作从剩余筹码中拿出的总数（含跟注部分，协议语义）
    //   raiseTo  = 本街行动后自己的总投入（更符合“加注到 X”的直觉）
    json act(const std::string& action,
             std::optional<int> amount,
             std::optional<int> raiseTo);

    // 房间操作：sit | stand | ready | unready | start | next_hand | rebuy |
    // create_room | join_room。seat 仅 sit 使用；roomCode 仅 join_room 使用。
    json room(const std::string& op,
              std::optional<int> seat,
              const std::string& roomCode);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace holdem::agent

#endif
