#include "holdem/client/remote_session.h"

#include "holdem/client/tcp_client_connection.h"
#include "holdem/version.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <utility>

namespace holdem::client {

namespace {

std::string errorText(const protocol::ProtocolError& error) {
    return error.what();
}

} // namespace

struct RemoteSession::Impl {
    mutable std::mutex mutex;
    std::condition_variable cv;
    RemoteView state;
    std::shared_ptr<IClientConnection> connection;
    std::atomic<std::uint64_t> nextRequest{1};
    std::uint64_t connectionGeneration = 0;
    // 结算时服务端先发 room_state(Settled)，再发最终 table_view；
    // 暂存前者，等最终牌桌视图到达后一次性应用，避免中间出现
    // “Settled 房间 + 进行中牌桌”的不一致画面。
    std::optional<protocol::RoomState> pendingRoom;

    // 当前行动倒计时。服务端只在轮到本人时给出剩余毫秒，客户端在收到
    // 该回合的首次视图时换算成本地截止时间，之后按本地时钟平滑推进。
    std::chrono::steady_clock::time_point actionDeadline{};
    int actionBudgetMs = 0;

    void updateActionTimer(const protocol::TableView& view) {
        if (!view.table.awaitingHumanAction) {
            actionDeadline = {};
            actionBudgetMs = 0;
            return;
        }
        const bool sameTurn = state.table.has_value()
            && state.table->meta.handId == view.meta.handId
            && state.table->meta.turnSeq == view.meta.turnSeq
            && state.table->table.awaitingHumanAction;
        if (sameTurn || view.meta.actionDeadlineMs <= 0) return;
        actionBudgetMs = view.meta.actionDeadlineMs;
        actionDeadline = std::chrono::steady_clock::now()
            + std::chrono::milliseconds(actionBudgetMs);
    }

    std::string nextRequestId() {
        return "c" + std::to_string(nextRequest.fetch_add(1));
    }

    bool sendEnvelope(const protocol::Envelope& envelope) {
        std::shared_ptr<IClientConnection> active;
        {
            std::lock_guard<std::mutex> lock(mutex);
            active = connection;
        }
        if (!active || !active->connected()) return false;
        return active->send(envelope);
    }

    template<typename T>
    bool sendMessage(const char* type, const T& payload) {
        try {
            return sendEnvelope(
                protocol::makeMessage(type, payload, nextRequestId()));
        } catch (const std::exception&) {
            return false;
        }
    }

    void onMessage(const protocol::Envelope& envelope,
                   std::uint64_t generation);
    void onClosed(std::uint64_t generation);

    void setError(const std::string& message) {
        state.lastError = protocol::ErrorResponse{
            protocol::ErrorCode::Internal, message, std::nullopt};
    }
};

void RemoteSession::Impl::onClosed(std::uint64_t generation) {
    std::lock_guard<std::mutex> lock(mutex);
    if (generation != connectionGeneration) return;
    state.phase = SessionPhase::Disconnected;
    ++state.generation;
    cv.notify_all();
}

void RemoteSession::Impl::onMessage(
    const protocol::Envelope& envelope, std::uint64_t generation) {
    std::lock_guard<std::mutex> lock(mutex);
    if (generation != connectionGeneration) return;
    try {
        const std::string& type = envelope.type;
        if (type == protocol::message_type::helloOk) {
            const protocol::HelloOk hello =
                protocol::parsePayload<protocol::HelloOk>(
                    envelope, protocol::message_type::helloOk);
            state.playerId = hello.playerId;
            state.sessionToken = hello.sessionToken;
            // hello_ok 表示这是一个新的身份绑定。即使客户端还缓存着上一
            // 个会话的房间（例如建房后离开再重新连接），也必须清空，
            // 否则界面会把旧房间当成当前房间并对它发送入座请求。
            pendingRoom.reset();
            state.room.reset();
            state.table.reset();
            state.roomCode.clear();
            state.handResult.reset();
            actionDeadline = {};
            actionBudgetMs = 0;
            state.lastError.reset();
            state.phase = SessionPhase::Lobby;
        } else if (type == protocol::message_type::resync) {
            const protocol::Resync resync =
                protocol::parsePayload<protocol::Resync>(
                    envelope, protocol::message_type::resync);
            pendingRoom.reset();
            state.room = resync.room;
            state.roomCode = resync.room.roomCode;
            if (resync.table.has_value()) {
                updateActionTimer(*resync.table);
            } else {
                actionDeadline = {};
                actionBudgetMs = 0;
            }
            state.table = resync.table;
            state.handResult = resync.handResult;
            state.lastError.reset();
            const bool inHand =
                resync.room.phase == protocol::RoomPhase::InHand
                || (resync.table.has_value()
                    && !resync.table->table.roundEnded);
            state.phase = inHand ? SessionPhase::InHand
                                 : SessionPhase::InRoom;
        } else if (type == protocol::message_type::roomState) {
            const protocol::RoomState room =
                protocol::parsePayload<protocol::RoomState>(
                    envelope, protocol::message_type::roomState);
            const bool deferSettlement =
                room.phase == protocol::RoomPhase::Settled
                && state.table.has_value()
                && !state.table->table.roundEnded;
            if (deferSettlement) {
                pendingRoom = room;
            } else {
                pendingRoom.reset();
                if (state.roomCode != room.roomCode
                    || room.phase == protocol::RoomPhase::Closed) {
                    state.table.reset();
                    state.handResult.reset();
                    actionDeadline = {};
                    actionBudgetMs = 0;
                }
                state.room = room;
                state.roomCode = room.roomCode;
                state.phase =
                    room.phase == protocol::RoomPhase::InHand
                    ? SessionPhase::InHand
                    : SessionPhase::InRoom;
            }
        } else if (type == protocol::message_type::tableView) {
            const protocol::TableView view =
                protocol::parsePayload<protocol::TableView>(
                    envelope, protocol::message_type::tableView);
            const std::uint64_t previousHand =
                state.table.has_value() ? state.table->meta.handId : 0;
            bool accept = true;
            if (state.table.has_value()) {
                if (view.meta.handId < state.table->meta.handId) {
                    accept = false;
                } else if (view.meta.handId == state.table->meta.handId
                           && view.meta.tableSeq
                               < state.table->meta.tableSeq) {
                    accept = false;
                }
            }
            if (accept) {
                if (!state.table.has_value()
                    || state.table->meta.handId != view.meta.handId) {
                    state.handResult.reset();
                }
                updateActionTimer(view);
                state.table = view;
                state.roomCode = view.meta.roomCode;
                state.phase = SessionPhase::InHand;

                if (pendingRoom.has_value()) {
                    if (view.table.roundEnded) {
                        const protocol::RoomState room = *pendingRoom;
                        pendingRoom.reset();
                        state.room = room;
                        state.roomCode = room.roomCode;
                        state.phase =
                            room.phase == protocol::RoomPhase::InHand
                            ? SessionPhase::InHand
                            : SessionPhase::InRoom;
                    } else if (view.meta.handId != previousHand) {
                        pendingRoom.reset();
                    }
                }
            }
        } else if (type == protocol::message_type::handResult) {
            state.handResult =
                protocol::parsePayload<protocol::HandResult>(
                    envelope, protocol::message_type::handResult);
        } else if (type == protocol::message_type::actionAck) {
            state.lastAck =
                protocol::parsePayload<protocol::ActionAck>(
                    envelope, protocol::message_type::actionAck);
        } else if (type == protocol::message_type::error) {
            state.lastError =
                protocol::parsePayload<protocol::ErrorResponse>(
                    envelope, protocol::message_type::error);
            if (state.phase == SessionPhase::Reconnecting
                && state.lastError->code
                    == protocol::ErrorCode::Unauthorized) {
                // resume 被拒绝意味着 token 已失效；清掉会话缓存并退出
                // Reconnecting，避免客户端永久卡在重连状态。
                pendingRoom.reset();
                state.room.reset();
                state.table.reset();
                state.roomCode.clear();
                state.handResult.reset();
                actionDeadline = {};
                actionBudgetMs = 0;
                state.sessionToken.clear();
                state.phase = SessionPhase::Disconnected;
            }
        } else if (type == protocol::message_type::pong) {
            state.lastPong = protocol::parsePayload<protocol::Pong>(
                envelope, protocol::message_type::pong);
        }
    } catch (const protocol::ProtocolError& error) {
        setError(std::string("invalid server message: ") + errorText(error));
    } catch (const std::exception& error) {
        setError(std::string("client error: ") + error.what());
    }
    ++state.generation;
    cv.notify_all();
}

RemoteSession::RemoteSession() : impl_(std::make_unique<Impl>()) {}

RemoteSession::~RemoteSession() {
    close();
}

bool RemoteSession::connect(const std::string& host, std::uint16_t port,
                            std::string* error) {
    auto connection = TcpClientConnection::connect(host, port, error);
    if (!connection) return false;
    attach(std::move(connection));
    return true;
}

void RemoteSession::attach(std::unique_ptr<IClientConnection> connection) {
    if (!connection) return;
    std::shared_ptr<IClientConnection> next(std::move(connection));

    std::shared_ptr<IClientConnection> old;
    std::uint64_t generation = 0;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        old = std::move(impl_->connection);
        impl_->connection = next;
        impl_->state.phase = SessionPhase::Connecting;
        generation = ++impl_->connectionGeneration;
        ++impl_->state.generation;
    }
    if (old) old->close();
    impl_->cv.notify_all();
    next->start(
        [this, generation](const protocol::Envelope& envelope) {
            impl_->onMessage(envelope, generation);
        },
        [this, generation] { impl_->onClosed(generation); });
}

void RemoteSession::close() {
    std::shared_ptr<IClientConnection> connection;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        connection = std::move(impl_->connection);
        ++impl_->connectionGeneration;
        impl_->state.phase = SessionPhase::Disconnected;
        // 主动关闭意味着当前会话结束；清空房间缓存，避免下一次
        // 建房/加入时把旧房间状态误认为新会话的状态。
        impl_->pendingRoom.reset();
        impl_->state.room.reset();
        impl_->state.table.reset();
        impl_->state.roomCode.clear();
        impl_->state.handResult.reset();
        impl_->actionDeadline = {};
        impl_->actionBudgetMs = 0;
        ++impl_->state.generation;
    }
    impl_->cv.notify_all();
    if (connection) connection->close();
}

bool RemoteSession::sendHello(const std::string& nickname) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->state.playerName = nickname;
    }
    return impl_->sendMessage(protocol::message_type::hello,
                              protocol::Hello{holdem::kVersion, nickname});
}

bool RemoteSession::sendResume(const std::string& token) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->state.sessionToken = token;
        impl_->state.phase = SessionPhase::Reconnecting;
        ++impl_->state.generation;
    }
    impl_->cv.notify_all();
    return impl_->sendMessage(protocol::message_type::resume,
                              protocol::Resume{token, 0});
}

bool RemoteSession::createRoom(const protocol::RoomConfig& config) {
    return impl_->sendMessage(protocol::message_type::createRoom,
                              protocol::CreateRoom{config});
}

bool RemoteSession::joinRoom(const std::string& roomCode) {
    return impl_->sendMessage(protocol::message_type::joinRoom,
                              protocol::JoinRoom{roomCode});
}

bool RemoteSession::sit(int seat) {
    return impl_->sendMessage(protocol::message_type::sit,
                              protocol::Sit{seat});
}

bool RemoteSession::stand() {
    return impl_->sendMessage(protocol::message_type::stand,
                              protocol::Stand{});
}

bool RemoteSession::setReady(bool ready) {
    return impl_->sendMessage(protocol::message_type::ready,
                              protocol::Ready{ready});
}

bool RemoteSession::startGame() {
    return impl_->sendMessage(protocol::message_type::startGame,
                              protocol::StartGame{});
}

bool RemoteSession::rebuy() {
    return impl_->sendMessage(protocol::message_type::rebuy,
                              protocol::Rebuy{});
}

bool RemoteSession::submitAction(ACTION action, int amount) {
    const RemoteView view = snapshot();
    if (!view.table.has_value() || view.roomCode.empty()
        || !view.table->table.awaitingHumanAction) {
        return false;
    }
    protocol::PlayerAction message;
    message.roomCode = view.roomCode;
    message.handId = view.table->meta.handId;
    message.turnSeq = view.table->meta.turnSeq;
    message.action = action;
    message.amount = amount;
    return impl_->sendMessage(protocol::message_type::action, message);
}

bool RemoteSession::nextHand() {
    const RemoteView view = snapshot();
    if (view.roomCode.empty()) return false;
    return impl_->sendMessage(protocol::message_type::nextHand,
                              protocol::NextHand{view.roomCode});
}

bool RemoteSession::ping() {
    const auto nowMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count();
    return impl_->sendMessage(
        protocol::message_type::ping,
        protocol::Ping{static_cast<std::int64_t>(nowMs)});
}

RemoteView RemoteSession::snapshot() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->state;
}

std::uint64_t RemoteSession::generation() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->state.generation;
}

bool RemoteSession::waitForChange(std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(impl_->mutex);
    const std::uint64_t generation = impl_->state.generation;
    return impl_->cv.wait_for(lock, timeout, [this, generation] {
        return impl_->state.generation != generation;
    });
}

int RemoteSession::remainingActionMs() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->actionDeadline == std::chrono::steady_clock::time_point{}) {
        return 0;
    }
    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
        impl_->actionDeadline - std::chrono::steady_clock::now()).count();
    return remaining > 0 ? static_cast<int>(remaining) : 0;
}

float RemoteSession::actionTimeFraction() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->actionDeadline == std::chrono::steady_clock::time_point{}
        || impl_->actionBudgetMs <= 0) {
        return -1.0f;
    }
    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
        impl_->actionDeadline - std::chrono::steady_clock::now()).count();
    if (remaining <= 0) return 0.0f;
    const float fraction = static_cast<float>(remaining)
        / static_cast<float>(impl_->actionBudgetMs);
    return fraction > 1.0f ? 1.0f : fraction;
}

bool RemoteSession::startGame(const GameConfig& config) {
    if (config.playerCount < 2 || config.playerCount > 9
        || config.initialChips < 2) {
        return false;
    }
    const RemoteView view = snapshot();
    if (view.room.has_value()) return false;
    protocol::RoomConfig room;
    room.mode = config.mode;
    room.maxSeats = config.playerCount;
    room.startingChips = config.initialChips;
    room.fillWithBots = false;
    return createRoom(room);
}

bool RemoteSession::submitHumanAction(const ActionCommand& command) {
    return submitAction(command.action, command.amount);
}

bool RemoteSession::advanceBot() {
    // 服务端驱动 Bot，在线客户端无事可做。
    return true;
}

bool RemoteSession::settleRound() {
    // 服务端自动结算；返回 true 以兼容离线前端循环。
    return true;
}

bool RemoteSession::nextRound() {
    return nextHand();
}

void RemoteSession::returnToSetup() {
    // 在线模式暂无独立的“返回大厅”协议；保持当前会话。
}

void RemoteSession::dismissError() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->state.lastError.reset();
    ++impl_->state.generation;
    impl_->cv.notify_all();
}

ControllerView RemoteSession::view() const {
    const RemoteView remote = snapshot();
    ControllerView view;
    view.hasGame = remote.table.has_value();
    view.config.playerName = remote.playerName;
    if (remote.room.has_value()) {
        view.config.initialChips = remote.room->config.startingChips;
        view.config.mode = remote.room->config.mode;
        view.config.playerCount = remote.room->config.maxSeats;
    }
    if (remote.table.has_value()) {
        view.table = remote.table->table;
        view.config.playerCount =
            static_cast<int>(remote.table->table.players.size());
        view.config.humanPlayerIndex = remote.table->table.humanPlayerIndex;
    }
    if (remote.handResult.has_value()) {
        view.roundResult = remote.handResult->result;
    }
    if (remote.lastError.has_value()) {
        view.state = ControllerState::Error;
        view.errorMessage = remote.lastError->message;
    } else if (remote.table.has_value()) {
        if (remote.table->table.roundEnded) {
            view.state = ControllerState::RoundFinished;
        } else if (remote.table->table.awaitingHumanAction) {
            view.state = ControllerState::WaitingForHuman;
        } else {
            view.state = ControllerState::BotThinking;
        }
    } else {
        view.state = ControllerState::Setup;
    }
    return view;
}

} // namespace holdem::client
