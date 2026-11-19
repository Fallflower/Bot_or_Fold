#include "holdem/client/remote_session.h"

#include <cassert>
#include <chrono>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace holdem;
using namespace holdem::client;
using namespace holdem::protocol;

class FakeConnection final : public IClientConnection {
public:
    void start(MessageFn onMessage, CloseFn onClosed) override {
        onMessage_ = std::move(onMessage);
        onClosed_ = std::move(onClosed);
    }

    bool send(const Envelope& envelope) override {
        if (closed) return false;
        sent.push_back(envelope);
        return true;
    }

    void close() override {
        if (closed) return;
        closed = true;
        if (onClosed_) onClosed_();
    }

    bool connected() const override {
        return !closed;
    }

    void deliver(const Envelope& envelope) {
        if (onMessage_) onMessage_(envelope);
    }

    std::vector<Envelope> sent;
    bool closed = false;

private:
    MessageFn onMessage_;
    CloseFn onClosed_;
};

RoomState makeRoom(const std::string& code, RoomPhase phase) {
    RoomState room;
    room.roomCode = code;
    room.ownerId = 7;
    room.phase = phase;
    room.config = RoomConfig{GameMode::Standard, 2, 200, false};
    room.seats = {RoomSeat{0, 7, "Alice", false, true, false}};
    return room;
}

TableView makeView(const std::string& code, std::uint64_t handId,
                   std::uint64_t tableSeq, std::uint64_t turnSeq,
                   bool awaiting) {
    TableView view;
    view.meta = TableMeta{code, handId, tableSeq, turnSeq, 1000};
    TableSnapshot& table = view.table;
    table.stateCode = 0;
    table.state = "preflop";
    table.pot = 3;
    table.dealerIndex = 1;
    table.activePlayerIndex = awaiting ? 0 : 1;
    table.humanPlayerIndex = 0;
    table.roundEnded = false;
    table.roundSettled = false;
    table.awaitingHumanAction = awaiting;
    if (awaiting) {
        table.decision.playerIndex = 0;
        table.decision.human = true;
        table.decision.chipsToCall = 2;
        table.decision.minRaise = 3;
        table.decision.maxRaise = 198;
        table.decision.legalActions = {FOLD, CALL, RAISE};
    }

    PlayerSnapshot alice;
    alice.index = 0;
    alice.name = "Alice";
    alice.position = " S B ";
    alice.chips = 198;
    alice.committed = 2;
    alice.active = awaiting;
    alice.human = true;
    alice.lastAction = actInfo();
    alice.cards = {CardSnapshot{12, 2, true},
                   CardSnapshot{10, 1, true}};
    table.players.push_back(alice);

    PlayerSnapshot bob;
    bob.index = 1;
    bob.name = "Bob";
    bob.position = " B B ";
    bob.chips = 199;
    bob.committed = 1;
    bob.active = !awaiting;
    bob.human = false;
    bob.lastAction = actInfo();
    bob.cards = {CardSnapshot{}, CardSnapshot{}};
    table.players.push_back(bob);
    return view;
}

FakeConnection* attach(RemoteSession& session) {
    auto connection = std::make_unique<FakeConnection>();
    FakeConnection* raw = connection.get();
    session.attach(std::move(connection));
    return raw;
}

const Envelope* lastSent(const FakeConnection& connection,
                         std::string_view type) {
    for (auto it = connection.sent.rbegin(); it != connection.sent.rend();
         ++it) {
        if (std::string_view(it->type) == type) return &*it;
    }
    return nullptr;
}

} // namespace

int main() {
    // 握手与会话令牌。
    {
        RemoteSession session;
        FakeConnection* connection = attach(session);
        assert(session.snapshot().phase == SessionPhase::Connecting);
        session.sendHello("Alice");
        const Envelope* helloEnvelope =
            lastSent(*connection, message_type::hello);
        assert(helloEnvelope != nullptr);
        const Hello hello = parsePayload<Hello>(*helloEnvelope,
                                                message_type::hello);
        assert(hello.nickname == "Alice");

        connection->deliver(makeMessage(
            message_type::helloOk,
            HelloOk{7, "token-7", "0.1.0"}, "h1"));
        const RemoteView afterHello = session.snapshot();
        assert(afterHello.phase == SessionPhase::Lobby);
        assert(afterHello.playerId == 7);
        assert(afterHello.sessionToken == "token-7");
        assert(afterHello.playerName == "Alice");

        RoomConfig config;
        config.mode = GameMode::ShortDeck;
        config.maxSeats = 3;
        config.startingChips = 500;
        config.fillWithBots = true;
        session.createRoom(config);
        const Envelope* createEnvelope =
            lastSent(*connection, message_type::createRoom);
        assert(createEnvelope != nullptr);
        const CreateRoom create =
            parsePayload<CreateRoom>(*createEnvelope,
                                     message_type::createRoom);
        assert(create.config.mode == GameMode::ShortDeck);
        assert(create.config.maxSeats == 3);
        assert(create.config.startingChips == 500);
        assert(create.config.fillWithBots);

        connection->deliver(makeMessage(
            message_type::roomState, makeRoom("ABC123", RoomPhase::Waiting),
            "s1"));
        const RemoteView afterRoom = session.snapshot();
        assert(afterRoom.phase == SessionPhase::InRoom);
        assert(afterRoom.roomCode == "ABC123");
        assert(afterRoom.room.has_value());
    }

    // 视图顺序、动作发送、IGameFrontend 映射与重复动作。
    {
        RemoteSession session;
        FakeConnection* connection = attach(session);
        session.sendHello("Alice");
        connection->deliver(makeMessage(
            message_type::helloOk,
            HelloOk{7, "token-7", "0.1.0"}, "h1"));
        connection->deliver(makeMessage(
            message_type::roomState, makeRoom("ABC123", RoomPhase::Waiting),
            "s1"));

        connection->deliver(makeMessage(
            message_type::tableView,
            makeView("ABC123", 1, 5, 3, true), "t5"));
        RemoteView view = session.snapshot();
        assert(view.phase == SessionPhase::InHand);
        assert(view.table.has_value());
        assert(view.table->meta.tableSeq == 5);

        // 更旧的视图不能覆盖当前状态。
        connection->deliver(makeMessage(
            message_type::tableView,
            makeView("ABC123", 1, 4, 2, false), "t4"));
        assert(session.snapshot().table->meta.tableSeq == 5);

        // 新一手即使 seq 更小也应接受。
        connection->deliver(makeMessage(
            message_type::tableView,
            makeView("ABC123", 2, 1, 1, true), "t2"));
        view = session.snapshot();
        assert(view.table->meta.handId == 2);
        assert(view.table->meta.tableSeq == 1);

        const std::size_t sentBefore = connection->sent.size();
        assert(session.submitHumanAction({RAISE, 12}));
        assert(connection->sent.size() == sentBefore + 1);
        const Envelope* actionEnvelope =
            lastSent(*connection, message_type::action);
        assert(actionEnvelope != nullptr);
        assert(!actionEnvelope->id.empty());
        const PlayerAction action =
            parsePayload<PlayerAction>(*actionEnvelope,
                                       message_type::action);
        assert(action.roomCode == "ABC123");
        assert(action.handId == 2);
        assert(action.turnSeq == 1);
        assert(action.action == RAISE);
        assert(action.amount == 12);

        const std::string firstId = actionEnvelope->id;
        assert(session.submitHumanAction({CALL, 0}));
        const Envelope* secondEnvelope =
            lastSent(*connection, message_type::action);
        assert(secondEnvelope != nullptr);
        assert(secondEnvelope->id != firstId);

        const ControllerView controllerView = session.view();
        assert(controllerView.hasGame);
        assert(controllerView.state == ControllerState::WaitingForHuman);
        assert(controllerView.table.players.size() == 2);
        assert(controllerView.config.playerCount == 2);
        assert(controllerView.config.humanPlayerIndex == 0);
        assert(session.advanceBot());
        assert(session.settleRound());

        // 非行动座位不能发送动作。
        connection->deliver(makeMessage(
            message_type::tableView,
            makeView("ABC123", 2, 2, 2, false), "t3"));
        const std::size_t beforeIdle = connection->sent.size();
        assert(!session.submitHumanAction({CALL, 0}));
        assert(connection->sent.size() == beforeIdle);
    }

    // 结算消息合并：room_state(Settled) 先到、最终 table_view 后到时，
    // 不应出现“Settled 房间 + 进行中牌桌”的中间视图。
    {
        RemoteSession session;
        FakeConnection* connection = attach(session);
        session.sendHello("Alice");
        connection->deliver(makeMessage(
            message_type::helloOk,
            HelloOk{7, "token-7", "0.1.0"}, "h1"));
        connection->deliver(makeMessage(
            message_type::roomState,
            makeRoom("ABC123", RoomPhase::InHand), "r1"));
        connection->deliver(makeMessage(
            message_type::tableView,
            makeView("ABC123", 2, 1, 1, true), "t1"));
        assert(session.snapshot().room->phase == RoomPhase::InHand);

        connection->deliver(makeMessage(
            message_type::roomState,
            makeRoom("ABC123", RoomPhase::Settled), "r2"));
        // 结算房间状态被暂存，等待最终牌桌视图。
        assert(session.snapshot().room->phase == RoomPhase::InHand);
        assert(!session.snapshot().table->table.roundEnded);

        TableView ended = makeView("ABC123", 2, 2, 2, false);
        ended.table.stateCode = 4;
        ended.table.state = "end";
        ended.table.roundEnded = true;
        ended.table.roundSettled = true;
        ended.table.activePlayerIndex = -1;
        ended.table.awaitingHumanAction = false;
        ended.table.decision = DecisionRequest{};
        for (PlayerSnapshot& player : ended.table.players) {
            player.active = false;
        }
        connection->deliver(makeMessage(
            message_type::tableView, ended, "t2"));
        const RemoteView settled = session.snapshot();
        assert(settled.room->phase == RoomPhase::Settled);
        assert(settled.table->table.roundEnded);
        assert(settled.phase == SessionPhase::InRoom);
    }

    // 错误、下一手、心跳、resync 与连接关闭。
    {
        RemoteSession session;
        FakeConnection* connection = attach(session);
        session.sendHello("Alice");
        connection->deliver(makeMessage(
            message_type::helloOk,
            HelloOk{7, "token-7", "0.1.0"}, "h1"));
        connection->deliver(makeMessage(
            message_type::roomState, makeRoom("ABC123", RoomPhase::Waiting),
            "s1"));
        connection->deliver(makeMessage(
            message_type::tableView,
            makeView("ABC123", 1, 1, 1, true), "t1"));

        connection->deliver(makeMessage(
            message_type::error,
            ErrorResponse{ErrorCode::InvalidAmount, "bad amount", "c9"},
            "c9"));
        assert(session.snapshot().lastError.has_value());
        assert(session.view().state == ControllerState::Error);
        session.dismissError();
        assert(!session.snapshot().lastError.has_value());
        assert(session.view().state == ControllerState::WaitingForHuman);

        assert(session.nextRound());
        const Envelope* nextEnvelope =
            lastSent(*connection, message_type::nextHand);
        assert(nextEnvelope != nullptr);
        assert(parsePayload<NextHand>(*nextEnvelope,
                                      message_type::nextHand)
                   .roomCode
               == "ABC123");

        assert(session.ping());
        const Envelope* pingEnvelope =
            lastSent(*connection, message_type::ping);
        assert(pingEnvelope != nullptr);
        const Ping ping =
            parsePayload<Ping>(*pingEnvelope, message_type::ping);
        assert(ping.clientTimeMs > 0);
        connection->deliver(makeMessage(
            message_type::pong, Pong{ping.clientTimeMs, 42}, "p1"));
        assert(session.snapshot().lastPong.has_value());

        // resync 直接恢复房间与牌桌。
        Resync resync;
        resync.room = makeRoom("XYZ789", RoomPhase::InHand);
        resync.table = makeView("XYZ789", 9, 4, 4, true);
        HandResult handResult;
        handResult.handId = 9;
        handResult.result.settled = true;
        resync.handResult = handResult;
        connection->deliver(makeMessage(message_type::resync, resync, "r1"));
        const RemoteView afterResync = session.snapshot();
        assert(afterResync.roomCode == "XYZ789");
        assert(afterResync.phase == SessionPhase::InHand);
        assert(afterResync.table.has_value());
        assert(afterResync.table->meta.handId == 9);
        assert(afterResync.handResult.has_value());
        assert(afterResync.handResult->handId == 9);

        connection->close();
        assert(session.snapshot().phase == SessionPhase::Disconnected);
    }

    // 替换连接时旧连接的关闭回调不能把新连接的 Connecting 状态覆盖。
    {
        RemoteSession session;
        (void)attach(session);
        FakeConnection* second = attach(session);
        // 旧连接在 attach 时同步触发 onClosed；代次检查必须使其
        // 不能覆盖新连接的 Connecting 状态。
        assert(session.snapshot().phase == SessionPhase::Connecting);
        second->deliver(makeMessage(
            message_type::helloOk, HelloOk{22, "new", "0.1.0"}, "new"));
        assert(session.snapshot().playerId == 22);
    }

    // 新连接收到 hello_ok 时清空上一会话缓存的房间，
    // 避免“建房 -> 离开 -> 再建房”后仍对旧房间入座。
    {
        RemoteSession session;
        FakeConnection* first = attach(session);
        first->deliver(makeMessage(
            message_type::roomState, makeRoom("OLD123", RoomPhase::Waiting),
            "r-old"));
        assert(session.snapshot().room.has_value());

        FakeConnection* second = attach(session);
        second->deliver(makeMessage(
            message_type::helloOk, HelloOk{11, "token-11", "0.1.0"}, "h"));
        const RemoteView fresh = session.snapshot();
        assert(fresh.phase == SessionPhase::Lobby);
        assert(!fresh.room.has_value());
        assert(!fresh.table.has_value());
        assert(fresh.roomCode.empty());
    }

    // 行动倒计时以首次收到的剩余毫秒建立本地截止时间。
    {
        RemoteSession session;
        FakeConnection* connection = attach(session);
        TableView view = makeView("ABC123", 3, 1, 1, true);
        view.meta.actionDeadlineMs = 2000;
        connection->deliver(makeMessage(
            message_type::tableView, view, "t-timer"));
        const int first = session.remainingActionMs();
        const float firstFraction = session.actionTimeFraction();
        assert(first > 1500 && first <= 2000);
        assert(firstFraction > 0.70f && firstFraction <= 1.0f);

        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        const int later = session.remainingActionMs();
        assert(later < first);
        assert(session.actionTimeFraction() < firstFraction);

        view.table.awaitingHumanAction = false;
        view.meta.actionDeadlineMs = 0;
        connection->deliver(makeMessage(
            message_type::tableView, view, "t-timer-end"));
        assert(session.actionTimeFraction() < 0.0f);
        assert(session.remainingActionMs() == 0);
    }

    // resume 被拒绝时退出 Reconnecting 并清空失效 token。
    {
        RemoteSession session;
        FakeConnection* connection = attach(session);
        session.sendResume("expired-token");
        connection->deliver(makeMessage(
            message_type::error,
            ErrorResponse{ErrorCode::Unauthorized, "unknown token",
                          std::string("r1")},
            "e1"));
        const RemoteView view = session.snapshot();
        assert(view.phase == SessionPhase::Disconnected);
        assert(view.sessionToken.empty());
        assert(view.lastError.has_value());
        assert(view.lastError->code == ErrorCode::Unauthorized);
    }

    // 主动 close() 也应清空房间缓存。
    {
        RemoteSession session;
        FakeConnection* connection = attach(session);
        connection->deliver(makeMessage(
            message_type::roomState, makeRoom("OLD456", RoomPhase::Waiting),
            "r-old"));
        assert(session.snapshot().room.has_value());
        session.close();
        const RemoteView closed = session.snapshot();
        assert(closed.phase == SessionPhase::Disconnected);
        assert(!closed.room.has_value());
        assert(!closed.table.has_value());
        assert(closed.roomCode.empty());
    }

    // waitForChange 能被连接线程的消息唤醒。
    {
        RemoteSession session;
        FakeConnection* connection = attach(session);
        std::thread notifier([connection] {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            connection->deliver(makeMessage(
                message_type::helloOk,
                HelloOk{8, "token-8", "0.1.0"}, "h"));
        });
        assert(session.waitForChange(std::chrono::milliseconds(1000)));
        notifier.join();
        assert(session.snapshot().playerId == 8);
    }

    // IGameFrontend::startGame(GameConfig) 映射为 create_room。
    {
        RemoteSession session;
        FakeConnection* connection = attach(session);
        session.sendHello("New Player");
        connection->deliver(makeMessage(
            message_type::helloOk,
            HelloOk{9, "token-9", "0.1.0"}, "h"));
        GameConfig config;
        config.playerName = "New Player";
        config.playerCount = 3;
        config.initialChips = 300;
        config.mode = GameMode::ShortDeck;
        assert(session.startGame(config));
        const Envelope* envelope =
            lastSent(*connection, message_type::createRoom);
        assert(envelope != nullptr);
        const CreateRoom create =
            parsePayload<CreateRoom>(*envelope,
                                     message_type::createRoom);
        assert(create.config.mode == GameMode::ShortDeck);
        assert(create.config.maxSeats == 3);
        assert(create.config.startingChips == 300);

        connection->deliver(makeMessage(
            message_type::roomState, makeRoom("NEW123", RoomPhase::Waiting),
            "s"));
        assert(!session.startGame(config));
    }

    return 0;
}
