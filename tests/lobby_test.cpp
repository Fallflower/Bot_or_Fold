#include "holdem/protocol/messages.h"
#include "holdem/server/lobby.h"

#include <cassert>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace holdem;
using namespace holdem::server;

struct FakeClock {
    TimePoint value{};
    FakeClock() : value(TimePoint{} + std::chrono::seconds(100)) {}
};

struct Outbox {
    std::vector<std::pair<std::uint64_t, protocol::Envelope>> messages;

    const protocol::Envelope* last(std::uint64_t connectionId,
                                   std::string_view type) const {
        for (auto it = messages.rbegin(); it != messages.rend(); ++it) {
            if (it->first == connectionId && it->second.type == type) {
                return &it->second;
            }
        }
        return nullptr;
    }
};

template<typename T>
T parseLast(const Outbox& outbox, std::uint64_t connectionId,
            const char* type) {
    const protocol::Envelope* envelope = outbox.last(connectionId, type);
    assert(envelope != nullptr);
    return protocol::parsePayload<T>(*envelope, type);
}

void expectError(std::uint64_t connectionId, const Outbox& outbox,
                 protocol::ErrorCode code, const std::string& requestId) {
    const protocol::Envelope* envelope =
        outbox.last(connectionId, protocol::message_type::error);
    assert(envelope != nullptr);
    const protocol::ErrorResponse error =
        protocol::parsePayload<protocol::ErrorResponse>(
            *envelope, protocol::message_type::error);
    assert(error.code == code);
    assert(error.requestId.has_value());
    assert(*error.requestId == requestId);
}

} // namespace

int main() {
    FakeClock clock;
    Outbox outbox;
    LobbyOptions options;
    options.roomOptions.seedBase = 0x4321;
    options.roomOptions.actionTimeout = std::chrono::seconds(30);
    options.roomOptions.nextHandDelay = std::chrono::seconds(5);

    Lobby lobby(
        options,
        [&](std::uint64_t connectionId,
            const protocol::Envelope& envelope) {
            outbox.messages.emplace_back(connectionId, envelope);
        },
        [&] { return clock.value; });

    // hello 必须解析出玩家 ID 与会话令牌。
    lobby.handle(1, protocol::makeMessage(protocol::message_type::hello,
                                          protocol::Hello{"1.0.0", "Alice"},
                                          "h1"));
    const protocol::HelloOk alice =
        protocol::parsePayload<protocol::HelloOk>(
            *outbox.last(1, protocol::message_type::helloOk),
            protocol::message_type::helloOk);
    assert(alice.playerId != 0);
    assert(alice.sessionToken.size() == 43);
    for (char ch : alice.sessionToken) {
        assert((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')
               || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_');
    }

    lobby.handle(2, protocol::makeMessage(protocol::message_type::hello,
                                          protocol::Hello{"1.0.0", "Bob"},
                                          "h2"));
    const protocol::HelloOk bob =
        protocol::parsePayload<protocol::HelloOk>(
            *outbox.last(2, protocol::message_type::helloOk),
            protocol::message_type::helloOk);
    lobby.handle(3, protocol::makeMessage(protocol::message_type::hello,
                                          protocol::Hello{"1.0.0", "Carol"},
                                          "h3"));
    const protocol::HelloOk carol =
        protocol::parsePayload<protocol::HelloOk>(
            *outbox.last(3, protocol::message_type::helloOk),
            protocol::message_type::helloOk);

    // 未认证连接不能直接建房。
    lobby.handle(9, protocol::makeMessage(
                        protocol::message_type::createRoom,
                        protocol::CreateRoom{
                            protocol::RoomConfig{GameMode::Standard, 3, 200,
                                                 false}},
                        "unauth"));
    expectError(9, outbox, protocol::ErrorCode::Unauthorized, "unauth");

    // 房主建房。
    protocol::RoomConfig config;
    config.mode = GameMode::Standard;
    config.maxSeats = 4;
    config.startingChips = 200;
    config.fillWithBots = false;
    lobby.handle(1, protocol::makeMessage(
                        protocol::message_type::createRoom,
                        protocol::CreateRoom{config}, "create"));
    const protocol::RoomState roomState =
        parseLast<protocol::RoomState>(outbox, 1,
                                       protocol::message_type::roomState);
    const std::string roomCode = roomState.roomCode;
    assert(roomCode.size() == 4);
    assert(roomCode[0] >= '1' && roomCode[0] <= '9');
    for (char ch : roomCode) {
        assert(std::isdigit(static_cast<unsigned char>(ch)) != 0);
    }
    assert(roomState.ownerId == alice.playerId);
    assert(roomState.seats.size() == 1);
    assert(roomState.seats[0].playerId == alice.playerId);
    assert(roomState.seats[0].ready);

    // 另外两人加入。
    lobby.handle(2, protocol::makeMessage(protocol::message_type::joinRoom,
                                          protocol::JoinRoom{roomCode}, "join2"));
    lobby.handle(3, protocol::makeMessage(protocol::message_type::joinRoom,
                                          protocol::JoinRoom{roomCode}, "join3"));
    lobby.handle(7, protocol::makeMessage(protocol::message_type::hello,
                                          protocol::Hello{"1.0.0", "Dave"},
                                          "h7"));
    lobby.handle(7, protocol::makeMessage(protocol::message_type::joinRoom,
                                          protocol::JoinRoom{roomCode}, "join7"));
    assert(lobby.roomCount() == 1);

    // 入座与准备。
    lobby.handle(1, protocol::makeMessage(protocol::message_type::sit,
                                          protocol::Sit{0}, "sit1"));
    lobby.handle(2, protocol::makeMessage(protocol::message_type::sit,
                                          protocol::Sit{1}, "sit2"));
    lobby.handle(3, protocol::makeMessage(protocol::message_type::sit,
                                          protocol::Sit{2}, "sit3"));
    for (std::uint64_t connection : {1, 2, 3}) {
        lobby.handle(connection,
                     protocol::makeMessage(protocol::message_type::ready,
                                           protocol::Ready{true}, "ready"));
    }

    // 非房主不能开局。
    lobby.handle(2, protocol::makeMessage(protocol::message_type::startGame,
                                          protocol::StartGame{}, "start-bad"));
    expectError(2, outbox, protocol::ErrorCode::Unauthorized, "start-bad");

    lobby.handle(1, protocol::makeMessage(protocol::message_type::startGame,
                                          protocol::StartGame{}, "start"));
    const protocol::RoomState inHand =
        parseLast<protocol::RoomState>(outbox, 1,
                                       protocol::message_type::roomState);
    assert(inHand.phase == protocol::RoomPhase::InHand);
    const protocol::TableView firstView =
        parseLast<protocol::TableView>(outbox, 1,
                                       protocol::message_type::tableView);
    assert(firstView.meta.roomCode == roomCode);
    assert(firstView.meta.handId >= 1);
    assert(firstView.table.players.size() == 3);

    // 未入座的 Dave 被移除，并收到 Closed 房间终态，而不是牌桌视图。
    const protocol::RoomState evicted =
        parseLast<protocol::RoomState>(outbox, 7,
                                       protocol::message_type::roomState);
    assert(evicted.phase == protocol::RoomPhase::Closed);
    assert(evicted.roomCode == roomCode);
    assert(outbox.last(7, protocol::message_type::tableView) == nullptr);

    // 找到一个非行动玩家，发送动作应被拒绝；动作必须带当前 turnSeq。
    std::uint64_t nonActiveConnection = 0;
    for (std::uint64_t connection : {1, 2, 3}) {
        const protocol::TableView view =
            parseLast<protocol::TableView>(outbox, connection,
                                           protocol::message_type::tableView);
        if (!view.table.awaitingHumanAction) {
            nonActiveConnection = connection;
            break;
        }
    }
    assert(nonActiveConnection != 0);
    protocol::PlayerAction badAction;
    badAction.roomCode = roomCode;
    badAction.handId = firstView.meta.handId;
    badAction.turnSeq = firstView.meta.turnSeq;
    badAction.action = CALL;
    badAction.amount = 0;
    lobby.handle(
        nonActiveConnection,
        protocol::makeMessage(protocol::message_type::action, badAction,
                              "bad-action"));
    expectError(nonActiveConnection, outbox,
                protocol::ErrorCode::NotYourTurn, "bad-action");

    // 心跳。
    lobby.handle(1, protocol::makeMessage(protocol::message_type::ping,
                                          protocol::Ping{12345}, "ping"));
    const protocol::Pong pong =
        parseLast<protocol::Pong>(outbox, 1, protocol::message_type::pong);
    assert(pong.clientTimeMs == 12345);
    assert(pong.serverTimeMs > 0);

    // 未知消息类型。
    protocol::Envelope unknown;
    unknown.type = "future_message";
    unknown.id = "unknown";
    lobby.handle(1, unknown);
    expectError(1, outbox, protocol::ErrorCode::BadRequest, "unknown");

    // 断线后使用会话令牌重连，收到 resync（包含房间与当前牌桌视图）。
    lobby.disconnect(1);
    const protocol::RoomState afterDisconnect =
        parseLast<protocol::RoomState>(outbox, 2,
                                       protocol::message_type::roomState);
    bool sawDisconnected = false;
    for (const protocol::RoomSeat& seat : afterDisconnect.seats) {
        if (seat.playerId == alice.playerId) {
            sawDisconnected = !seat.connected;
        }
    }
    assert(sawDisconnected);

    const std::size_t sessionsBeforeResume = lobby.sessionCount();
    lobby.handle(
        4, protocol::makeMessage(protocol::message_type::resume,
                                 protocol::Resume{alice.sessionToken, 1},
                                 "resume"));
    const protocol::Resync resync =
        parseLast<protocol::Resync>(outbox, 4,
                                    protocol::message_type::resync);
    assert(resync.room.roomCode == roomCode);
    assert(resync.room.phase == protocol::RoomPhase::InHand);
    assert(resync.table.has_value());
    assert(resync.table->table.humanPlayerIndex >= 0);
    assert(lobby.sessionCount() == sessionsBeforeResume);
    assert(bob.playerId != 0 && carol.playerId != 0);

    // 断线会话在没有房间后按 TTL 回收，token 随即失效。
    lobby.handle(5, protocol::makeMessage(
                        protocol::message_type::hello,
                        protocol::Hello{"1.0.0", "Dave"}, "h5"));
    const protocol::HelloOk dave =
        protocol::parsePayload<protocol::HelloOk>(
            *outbox.last(5, protocol::message_type::helloOk),
            protocol::message_type::helloOk);
    const std::size_t sessionsBeforeExpiry = lobby.sessionCount();
    lobby.disconnect(5);
    clock.value += std::chrono::milliseconds(61000);
    lobby.tick(clock.value);
    assert(lobby.sessionCount() + 1 == sessionsBeforeExpiry);
    lobby.handle(6, protocol::makeMessage(
                        protocol::message_type::resume,
                        protocol::Resume{dave.sessionToken, 0}, "resume-expired"));
    expectError(6, outbox, protocol::ErrorCode::Unauthorized,
                "resume-expired");

    return 0;
}
