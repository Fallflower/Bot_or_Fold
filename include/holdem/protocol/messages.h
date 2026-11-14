#ifndef HOLDEM_PROTOCOL_MESSAGES_H
#define HOLDEM_PROTOCOL_MESSAGES_H

#include "gameConfig.h"
#include "gameState.h"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace holdem::protocol {

using json = nlohmann::json;

inline constexpr int kProtocolVersion = 1;
inline constexpr std::size_t kMaxMessageBytes = 64 * 1024;

// 与设计文档 §5.6 对齐的协议错误码。
enum class ErrorCode : int {
    BadRequest = 1000,
    UnsupportedVersion = 1001,
    Unauthorized = 1002,
    RoomNotFound = 1003,
    RoomFull = 1004,
    SeatTaken = 1005,
    NotYourTurn = 1006,
    StaleTurn = 1007,
    IllegalAction = 1008,
    InvalidAmount = 1009,
    RateLimited = 1010,
    InvalidRoomState = 1011,
    Internal = 1099
};

class ProtocolError final : public std::runtime_error {
public:
    ProtocolError(ErrorCode code, const std::string& message)
        : std::runtime_error(message), code_(code) {}

    ErrorCode code() const noexcept { return code_; }

private:
    ErrorCode code_;
};

// ---------------------------------------------------------------------------
// Envelope
// ---------------------------------------------------------------------------

struct Envelope {
    int version = kProtocolVersion;
    std::string type;
    std::string id;
    json payload = json::object();
};

// ---------------------------------------------------------------------------
// Client -> server messages
// ---------------------------------------------------------------------------

struct Hello {
    std::string clientVersion;
    std::string nickname;
};

struct HelloOk {
    std::uint64_t playerId = 0;
    std::string sessionToken;
    std::string serverVersion;
};

enum class RoomPhase {
    Waiting,
    InHand,
    Settled,
    Closed
};

struct RoomConfig {
    GameMode mode = GameMode::Standard;
    int maxSeats = 2;
    int startingChips = 200;
    bool fillWithBots = false;
};

struct CreateRoom {
    RoomConfig config;
};

struct JoinRoom {
    std::string roomCode;
};

struct Sit {
    int seat = 0;
};

struct Stand {};

struct Ready {
    bool ready = false;
};

struct StartGame {};

struct Rebuy {};

struct PlayerAction {
    std::string roomCode;
    std::uint64_t handId = 0;
    std::uint64_t turnSeq = 0;
    ACTION action = FOLD;
    int amount = 0;
};

struct NextHand {
    std::string roomCode;
};

struct Resume {
    std::string sessionToken;
    std::uint64_t lastTableSeq = 0;
};

struct Ping {
    std::int64_t clientTimeMs = 0;
};

// ---------------------------------------------------------------------------
// Server -> client messages
// ---------------------------------------------------------------------------

struct RoomSeat {
    int seat = 0;
    std::uint64_t playerId = 0;
    std::string name;
    bool ready = false;
    bool connected = false;
    bool isBot = false;
    bool sittingOut = false;
};

struct RoomState {
    std::string roomCode;
    std::uint64_t ownerId = 0;
    RoomPhase phase = RoomPhase::Waiting;
    std::vector<RoomSeat> seats;
    RoomConfig config;
};

struct TableMeta {
    std::string roomCode;
    std::uint64_t handId = 0;
    std::uint64_t tableSeq = 0;
    std::uint64_t turnSeq = 0;
    int actionDeadlineMs = 0;
};

struct TableView {
    TableMeta meta;
    TableSnapshot table;
};

struct ActionAck {
    std::string requestId;
    std::uint64_t tableSeq = 0;
    std::uint64_t turnSeq = 0;
};

struct HandResult {
    std::uint64_t handId = 0;
    RoundResult result;
    int nextHandInMs = 0;
};

enum class PlayerEventKind {
    Joined,
    Left,
    Ready,
    Disconnected,
    Reconnected
};

struct PlayerEvent {
    PlayerEventKind event = PlayerEventKind::Joined;
    std::uint64_t playerId = 0;
    int seat = -1;
};

struct ErrorResponse {
    ErrorCode code = ErrorCode::BadRequest;
    std::string message;
    std::optional<std::string> requestId;
};

struct Pong {
    std::int64_t clientTimeMs = 0;
    std::int64_t serverTimeMs = 0;
};

struct Resync {
    RoomState room;
    std::optional<TableView> table;
    std::optional<HandResult> handResult;
};

// ---------------------------------------------------------------------------
// Message type names (设计文档 §5.2 / §5.3)
// ---------------------------------------------------------------------------

namespace message_type {
inline constexpr const char* hello = "hello";
inline constexpr const char* helloOk = "hello_ok";
inline constexpr const char* createRoom = "create_room";
inline constexpr const char* joinRoom = "join_room";
inline constexpr const char* sit = "sit";
inline constexpr const char* stand = "stand";
inline constexpr const char* ready = "ready";
inline constexpr const char* startGame = "start_game";
inline constexpr const char* rebuy = "rebuy";
inline constexpr const char* action = "action";
inline constexpr const char* nextHand = "next_hand";
inline constexpr const char* resume = "resume";
inline constexpr const char* ping = "ping";
inline constexpr const char* roomState = "room_state";
inline constexpr const char* tableView = "table_view";
inline constexpr const char* actionAck = "action_ack";
inline constexpr const char* handResult = "hand_result";
inline constexpr const char* playerEvent = "player_event";
inline constexpr const char* error = "error";
inline constexpr const char* pong = "pong";
inline constexpr const char* resync = "resync";
} // namespace message_type

// ---------------------------------------------------------------------------
// Envelope helpers
// ---------------------------------------------------------------------------

void to_json(json& j, const Envelope& value);
void from_json(const json& j, Envelope& value);

std::string serializeEnvelope(const Envelope& envelope);
Envelope parseEnvelope(std::string_view text);

template<typename T>
Envelope makeMessage(std::string type, const T& payload, std::string id = {}) {
    if (type.empty()) {
        throw ProtocolError(ErrorCode::BadRequest,
                            "message type must not be empty");
    }
    try {
        return Envelope{kProtocolVersion, std::move(type), std::move(id),
                        json(payload)};
    } catch (const ProtocolError&) {
        throw;
    } catch (const json::exception& error) {
        throw ProtocolError(
            ErrorCode::BadRequest,
            std::string("failed to encode payload: ") + error.what());
    }
}

template<typename T>
T parsePayload(const Envelope& envelope, std::string_view expectedType) {
    if (std::string_view(envelope.type) != expectedType) {
        throw ProtocolError(
            ErrorCode::BadRequest,
            "unexpected message type '" + envelope.type + "'");
    }
    try {
        return envelope.payload.get<T>();
    } catch (const ProtocolError&) {
        throw;
    } catch (const json::exception& error) {
        throw ProtocolError(
            ErrorCode::BadRequest,
            std::string("invalid payload: ") + error.what());
    }
}

// ---------------------------------------------------------------------------
// Protocol payload serializers (ADL; used by makeMessage/parsePayload)
// ---------------------------------------------------------------------------

#define HOLDEM_PROTOCOL_JSON(Type)                    \
    void to_json(json& j, const Type& value);          \
    void from_json(const json& j, Type& value)

HOLDEM_PROTOCOL_JSON(Hello);
HOLDEM_PROTOCOL_JSON(HelloOk);
HOLDEM_PROTOCOL_JSON(RoomConfig);
HOLDEM_PROTOCOL_JSON(CreateRoom);
HOLDEM_PROTOCOL_JSON(JoinRoom);
HOLDEM_PROTOCOL_JSON(Sit);
HOLDEM_PROTOCOL_JSON(Stand);
HOLDEM_PROTOCOL_JSON(Ready);
HOLDEM_PROTOCOL_JSON(StartGame);
HOLDEM_PROTOCOL_JSON(Rebuy);
HOLDEM_PROTOCOL_JSON(PlayerAction);
HOLDEM_PROTOCOL_JSON(NextHand);
HOLDEM_PROTOCOL_JSON(Resume);
HOLDEM_PROTOCOL_JSON(Ping);
HOLDEM_PROTOCOL_JSON(RoomSeat);
HOLDEM_PROTOCOL_JSON(RoomState);
HOLDEM_PROTOCOL_JSON(TableMeta);
HOLDEM_PROTOCOL_JSON(TableView);
HOLDEM_PROTOCOL_JSON(ActionAck);
HOLDEM_PROTOCOL_JSON(HandResult);
HOLDEM_PROTOCOL_JSON(PlayerEvent);
HOLDEM_PROTOCOL_JSON(ErrorResponse);
HOLDEM_PROTOCOL_JSON(Pong);
HOLDEM_PROTOCOL_JSON(Resync);

#undef HOLDEM_PROTOCOL_JSON

} // namespace holdem::protocol

// ---------------------------------------------------------------------------
// Core DTO serializers.
//
// The core types live in the global namespace, so ADL cannot find to_json /
// from_json declared under holdem::protocol. Explicit adl_serializer
// specializations keep the core headers free of JSON dependencies while still
// letting nlohmann handle nested vectors (cards, side pots, awards).
// ---------------------------------------------------------------------------

namespace nlohmann {

template<>
struct adl_serializer<CardSnapshot> {
    static void to_json(json& j, const CardSnapshot& value);
    static CardSnapshot from_json(const json& j);
};

template<>
struct adl_serializer<HandTypeDisplayData> {
    static void to_json(json& j, const HandTypeDisplayData& value);
    static HandTypeDisplayData from_json(const json& j);
};

template<>
struct adl_serializer<actInfo> {
    static void to_json(json& j, const actInfo& value);
    static actInfo from_json(const json& j);
};

template<>
struct adl_serializer<DecisionRequest> {
    static void to_json(json& j, const DecisionRequest& value);
    static DecisionRequest from_json(const json& j);
};

template<>
struct adl_serializer<PlayerSnapshot> {
    static void to_json(json& j, const PlayerSnapshot& value);
    static PlayerSnapshot from_json(const json& j);
};

template<>
struct adl_serializer<SidePot> {
    static void to_json(json& j, const SidePot& value);
    static SidePot from_json(const json& j);
};

template<>
struct adl_serializer<PlayerAward> {
    static void to_json(json& j, const PlayerAward& value);
    static PlayerAward from_json(const json& j);
};

template<>
struct adl_serializer<PotResult> {
    static void to_json(json& j, const PotResult& value);
    static PotResult from_json(const json& j);
};

template<>
struct adl_serializer<RoundResult> {
    static void to_json(json& j, const RoundResult& value);
    static RoundResult from_json(const json& j);
};

template<>
struct adl_serializer<TableSnapshot> {
    static void to_json(json& j, const TableSnapshot& value);
    static TableSnapshot from_json(const json& j);
};

} // namespace nlohmann

#endif
