#include "holdem/protocol/messages.h"

#include <algorithm>
#include <limits>
#include <string>
#include <utility>

namespace holdem::protocol {
namespace detail {

using nlohmann::json;

[[noreturn]] void fail(ErrorCode code, const std::string& message) {
    throw ProtocolError(code, message);
}

const json& asObject(const json& value, const char* context) {
    if (!value.is_object()) {
        fail(ErrorCode::BadRequest,
             std::string(context) + " must be a JSON object");
    }
    return value;
}

const json& fieldOf(const json& value, const char* context, const char* key) {
    asObject(value, context);
    const auto it = value.find(key);
    if (it == value.end()) {
        fail(ErrorCode::BadRequest,
             std::string("missing field '") + key + "' in " + context);
    }
    return *it;
}

std::string stringField(const json& value, const char* context,
                        const char* key) {
    const json& field = fieldOf(value, context, key);
    if (!field.is_string()) {
        fail(ErrorCode::BadRequest,
             std::string("field '") + key + "' in " + context
                 + " must be a string");
    }
    return field.get<std::string>();
}

bool boolField(const json& value, const char* context, const char* key) {
    const json& field = fieldOf(value, context, key);
    if (!field.is_boolean()) {
        fail(ErrorCode::BadRequest,
             std::string("field '") + key + "' in " + context
                 + " must be a boolean");
    }
    return field.get<bool>();
}

std::int64_t integerField(const json& value, const char* context,
                          const char* key, std::int64_t minimum,
                          std::int64_t maximum) {
    const json& field = fieldOf(value, context, key);
    if (!field.is_number_integer() && !field.is_number_unsigned()) {
        fail(ErrorCode::BadRequest,
             std::string("field '") + key + "' in " + context
                 + " must be an integer");
    }
    std::int64_t result = 0;
    try {
        if (field.is_number_unsigned()) {
            const std::uint64_t value = field.get<std::uint64_t>();
            // 先按无符号值判断，避免 unsigned 超出 INT64_MAX 后窄化为负数。
            if (maximum < 0
                || value > static_cast<std::uint64_t>(maximum)) {
                fail(ErrorCode::BadRequest,
                     std::string("field '") + key + "' in " + context
                         + " is out of range");
            }
            result = static_cast<std::int64_t>(value);
        } else {
            result = field.get<std::int64_t>();
        }
    } catch (const json::exception& error) {
        fail(ErrorCode::BadRequest,
             std::string("invalid field '") + key + "' in " + context + ": "
                 + error.what());
    }
    if (result < minimum || result > maximum) {
        fail(ErrorCode::BadRequest,
             std::string("field '") + key + "' in " + context
                 + " is out of range");
    }
    return result;
}

int intField(const json& value, const char* context, const char* key,
             int minimum, int maximum) {
    return static_cast<int>(
        integerField(value, context, key, minimum, maximum));
}

std::uint64_t uint64Field(const json& value, const char* context,
                          const char* key) {
    const json& field = fieldOf(value, context, key);
    if (field.is_number_unsigned()) {
        return field.get<std::uint64_t>();
    }
    if (field.is_number_integer()) {
        const std::int64_t signedValue = field.get<std::int64_t>();
        if (signedValue < 0) {
            fail(ErrorCode::BadRequest,
                 std::string("field '") + key + "' in " + context
                     + " must not be negative");
        }
        return static_cast<std::uint64_t>(signedValue);
    }
    fail(ErrorCode::BadRequest,
         std::string("field '") + key + "' in " + context
             + " must be an unsigned integer");
}

const json& arrayField(const json& value, const char* context,
                       const char* key) {
    const json& field = fieldOf(value, context, key);
    if (!field.is_array()) {
        fail(ErrorCode::BadRequest,
             std::string("field '") + key + "' in " + context
                 + " must be an array");
    }
    return field;
}

std::optional<std::string> optionalStringField(const json& value,
                                               const char* context,
                                               const char* key) {
    asObject(value, context);
    const auto it = value.find(key);
    if (it == value.end() || it->is_null()) {
        return std::nullopt;
    }
    if (!it->is_string()) {
        fail(ErrorCode::BadRequest,
             std::string("field '") + key + "' in " + context
                 + " must be a string");
    }
    return it->get<std::string>();
}

void validateRoomCode(const std::string& code) {
    if (code.size() != 6) {
        fail(ErrorCode::BadRequest, "roomCode must contain 6 characters");
    }
    for (char c : code) {
        const bool upper = c >= 'A' && c <= 'Z';
        const bool digit = c >= '0' && c <= '9';
        if (!upper && !digit) {
            fail(ErrorCode::BadRequest,
                 "roomCode must contain only A-Z and 0-9");
        }
    }
}

void validatePlayerName(const std::string& name) {
    if (name.empty() || name.size() > 64) {
        fail(ErrorCode::BadRequest, "player name must contain 1..64 bytes");
    }
    for (unsigned char ch : name) {
        if (ch < 0x20 || ch == 0x7F) {
            fail(ErrorCode::BadRequest,
                 "player name must not contain control characters");
        }
    }
}

void validateNickname(const std::string& nickname) {
    validatePlayerName(nickname);
}

void validatePositionText(const std::string& position) {
    if (position.size() > 16) {
        fail(ErrorCode::BadRequest, "position text is too long");
    }
}

void validateSessionToken(const std::string& token) {
    if (token.empty() || token.size() > 256) {
        fail(ErrorCode::BadRequest,
             "sessionToken must contain 1..256 characters");
    }
}

void validateVersionString(const std::string& version) {
    if (version.empty() || version.size() > 32) {
        fail(ErrorCode::BadRequest,
             "version string must contain 1..32 characters");
    }
}

const char* actionName(ACTION action) {
    switch (action) {
    case FOLD: return "fold";
    case CALL: return "call";
    case RAISE: return "raise";
    }
    fail(ErrorCode::Internal, "invalid ACTION value");
}

ACTION actionFromName(const std::string& name) {
    if (name == "fold") return FOLD;
    if (name == "call") return CALL;
    if (name == "raise") return RAISE;
    fail(ErrorCode::BadRequest, "unknown action '" + name + "'");
}

const char* modeName(GameMode mode) {
    switch (mode) {
    case GameMode::Standard: return "standard";
    case GameMode::ShortDeck: return "short_deck";
    }
    fail(ErrorCode::Internal, "invalid GameMode value");
}

GameMode modeFromName(const std::string& name) {
    if (name == "standard") return GameMode::Standard;
    if (name == "short_deck") return GameMode::ShortDeck;
    fail(ErrorCode::BadRequest, "unknown game mode '" + name + "'");
}

const char* phaseName(RoomPhase phase) {
    switch (phase) {
    case RoomPhase::Waiting: return "waiting";
    case RoomPhase::InHand: return "in_hand";
    case RoomPhase::Settled: return "settled";
    case RoomPhase::Closed: return "closed";
    }
    fail(ErrorCode::Internal, "invalid RoomPhase value");
}

RoomPhase phaseFromName(const std::string& name) {
    if (name == "waiting") return RoomPhase::Waiting;
    if (name == "in_hand") return RoomPhase::InHand;
    if (name == "settled") return RoomPhase::Settled;
    if (name == "closed") return RoomPhase::Closed;
    fail(ErrorCode::BadRequest, "unknown room phase '" + name + "'");
}

const char* eventName(PlayerEventKind event) {
    switch (event) {
    case PlayerEventKind::Joined: return "joined";
    case PlayerEventKind::Left: return "left";
    case PlayerEventKind::Ready: return "ready";
    case PlayerEventKind::Disconnected: return "disconnected";
    case PlayerEventKind::Reconnected: return "reconnected";
    }
    fail(ErrorCode::Internal, "invalid PlayerEventKind value");
}

PlayerEventKind eventFromName(const std::string& name) {
    if (name == "joined") return PlayerEventKind::Joined;
    if (name == "left") return PlayerEventKind::Left;
    if (name == "ready") return PlayerEventKind::Ready;
    if (name == "disconnected") return PlayerEventKind::Disconnected;
    if (name == "reconnected") return PlayerEventKind::Reconnected;
    fail(ErrorCode::BadRequest, "unknown player event '" + name + "'");
}

const char* stateName(int stateCode) {
    static const char* names[] = {"preflop", "flop", "turn", "river", "end"};
    if (stateCode < 0 || stateCode > 4) {
        fail(ErrorCode::BadRequest, "stateCode is out of range");
    }
    return names[stateCode];
}

void validateStateText(int stateCode, const std::string& state) {
    if (state != stateName(stateCode)) {
        fail(ErrorCode::BadRequest,
             "state does not match stateCode " + std::to_string(stateCode));
    }
}

std::vector<int> indexArrayField(const json& value, const char* context,
                                 const char* key) {
    const json& array = arrayField(value, context, key);
    std::vector<int> result;
    result.reserve(array.size());
    for (const json& item : array) {
        if (!item.is_number_integer() && !item.is_number_unsigned()) {
            fail(ErrorCode::BadRequest,
                 std::string("field '") + key + "' in " + context
                     + " must contain integers");
        }
        const std::int64_t index = item.get<std::int64_t>();
        if (index < 0 || index > 8) {
            fail(ErrorCode::BadRequest,
                 std::string("field '") + key + "' in " + context
                     + " contains an out-of-range player index");
        }
        result.push_back(static_cast<int>(index));
    }
    return result;
}

std::vector<ACTION> actionArrayField(const json& value, const char* context,
                                     const char* key) {
    const json& array = arrayField(value, context, key);
    if (array.size() > 3) {
        fail(ErrorCode::BadRequest,
             std::string("field '") + key + "' in " + context
                 + " contains too many actions");
    }
    std::vector<ACTION> result;
    result.reserve(array.size());
    for (const json& item : array) {
        if (!item.is_string()) {
            fail(ErrorCode::BadRequest,
                 std::string("field '") + key + "' in " + context
                     + " must contain strings");
        }
        const ACTION action = actionFromName(item.get<std::string>());
        if (std::find(result.begin(), result.end(), action) != result.end()) {
            fail(ErrorCode::BadRequest,
                 std::string("field '") + key + "' in " + context
                     + " contains duplicate actions");
        }
        result.push_back(action);
    }
    return result;
}

} // namespace detail

// ---------------------------------------------------------------------------
// Envelope
// ---------------------------------------------------------------------------

void to_json(json& j, const Envelope& value) {
    j = json::object();
    j["v"] = value.version;
    j["type"] = value.type;
    if (!value.id.empty()) {
        j["id"] = value.id;
    }
    j["payload"] = value.payload;
}

void from_json(const json& j, Envelope& value) {
    using detail::fieldOf;
    using detail::intField;
    using detail::stringField;

    detail::asObject(j, "envelope");
    const int version = intField(
        j, "envelope", "v", std::numeric_limits<int>::min(),
        std::numeric_limits<int>::max());
    if (version != kProtocolVersion) {
        detail::fail(ErrorCode::UnsupportedVersion,
                     "unsupported protocol version "
                         + std::to_string(version));
    }
    const std::string type = stringField(j, "envelope", "type");
    if (type.empty() || type.size() > 64) {
        detail::fail(ErrorCode::BadRequest, "message type must contain 1..64 characters");
    }

    std::string id;
    if (j.contains("id") && !j["id"].is_null()) {
        if (!j["id"].is_string()) {
            detail::fail(ErrorCode::BadRequest, "envelope id must be a string");
        }
        id = j["id"].get<std::string>();
        if (id.size() > 64) {
            detail::fail(ErrorCode::BadRequest, "envelope id is too long");
        }
    }

    json payload = json::object();
    if (j.contains("payload") && !j["payload"].is_null()) {
        if (!j["payload"].is_object()) {
            detail::fail(ErrorCode::BadRequest, "envelope payload must be an object");
        }
        payload = j["payload"];
    }

    value.version = version;
    value.type = type;
    value.id = std::move(id);
    value.payload = std::move(payload);
}

std::string serializeEnvelope(const Envelope& envelope) {
    if (envelope.version != kProtocolVersion) {
        detail::fail(ErrorCode::Internal,
                     "outbound envelope has an unsupported version");
    }
    if (envelope.type.empty() || envelope.type.size() > 64) {
        detail::fail(ErrorCode::Internal,
                     "outbound envelope type must contain 1..64 characters");
    }
    if (envelope.id.size() > 64) {
        detail::fail(ErrorCode::Internal,
                     "outbound envelope id is too long");
    }
    if (!envelope.payload.is_object()) {
        detail::fail(ErrorCode::Internal,
                     "outbound envelope payload must be an object");
    }

    json j = envelope;
    std::string text;
    try {
        text = j.dump();
    } catch (const json::exception& error) {
        detail::fail(ErrorCode::Internal,
                     std::string("failed to serialize envelope: ") + error.what());
    }
    if (text.size() > kMaxMessageBytes) {
        detail::fail(ErrorCode::Internal, "serialized message exceeds the size limit");
    }
    return text;
}

Envelope parseEnvelope(std::string_view text) {
    if (text.size() > kMaxMessageBytes) {
        detail::fail(ErrorCode::BadRequest, "message exceeds the size limit");
    }
    json parsed;
    try {
        parsed = json::parse(text.begin(), text.end());
    } catch (const json::exception& error) {
        detail::fail(ErrorCode::BadRequest,
                     std::string("invalid JSON: ") + error.what());
    }
    try {
        return parsed.get<Envelope>();
    } catch (const ProtocolError&) {
        throw;
    } catch (const json::exception& error) {
        detail::fail(ErrorCode::BadRequest,
                     std::string("invalid envelope: ") + error.what());
    }
}

// ---------------------------------------------------------------------------
// Client -> server payloads
// ---------------------------------------------------------------------------

void to_json(json& j, const Hello& value) {
    j = json::object();
    j["clientVersion"] = value.clientVersion;
    j["nickname"] = value.nickname;
}

void from_json(const json& j, Hello& value) {
    detail::asObject(j, "hello");
    value.clientVersion =
        detail::stringField(j, "hello", "clientVersion");
    value.nickname = detail::stringField(j, "hello", "nickname");
    detail::validateVersionString(value.clientVersion);
    detail::validateNickname(value.nickname);
}

void to_json(json& j, const HelloOk& value) {
    j = json::object();
    j["playerId"] = value.playerId;
    j["sessionToken"] = value.sessionToken;
    j["serverVersion"] = value.serverVersion;
}

void from_json(const json& j, HelloOk& value) {
    detail::asObject(j, "hello_ok");
    value.playerId = detail::uint64Field(j, "hello_ok", "playerId");
    value.sessionToken = detail::stringField(j, "hello_ok", "sessionToken");
    value.serverVersion = detail::stringField(j, "hello_ok", "serverVersion");
    detail::validateSessionToken(value.sessionToken);
    detail::validateVersionString(value.serverVersion);
}

void to_json(json& j, const RoomConfig& value) {
    j = json::object();
    j["mode"] = detail::modeName(value.mode);
    j["maxSeats"] = value.maxSeats;
    j["startingChips"] = value.startingChips;
    j["fillWithBots"] = value.fillWithBots;
}

void from_json(const json& j, RoomConfig& value) {
    detail::asObject(j, "room config");
    value.mode = detail::modeFromName(
        detail::stringField(j, "room config", "mode"));
    value.maxSeats = detail::intField(j, "room config", "maxSeats", 2, 9);
    value.startingChips =
        detail::intField(j, "room config", "startingChips", 2, 100000000);
    value.fillWithBots = detail::boolField(j, "room config", "fillWithBots");
}

void to_json(json& j, const CreateRoom& value) {
    j = json::object();
    j["config"] = value.config;
}

void from_json(const json& j, CreateRoom& value) {
    detail::asObject(j, "create_room");
    value.config = detail::fieldOf(j, "create_room", "config")
                       .get<RoomConfig>();
}

void to_json(json& j, const JoinRoom& value) {
    j = json::object();
    j["roomCode"] = value.roomCode;
}

void from_json(const json& j, JoinRoom& value) {
    detail::asObject(j, "join_room");
    value.roomCode = detail::stringField(j, "join_room", "roomCode");
    detail::validateRoomCode(value.roomCode);
}

void to_json(json& j, const Sit& value) {
    j = json::object();
    j["seat"] = value.seat;
}

void from_json(const json& j, Sit& value) {
    detail::asObject(j, "sit");
    value.seat = detail::intField(j, "sit", "seat", 0, 8);
}

void to_json(json& j, const Stand&) {
    j = json::object();
}

void from_json(const json& j, Stand&) {
    detail::asObject(j, "stand");
}

void to_json(json& j, const Ready& value) {
    j = json::object();
    j["ready"] = value.ready;
}

void from_json(const json& j, Ready& value) {
    detail::asObject(j, "ready");
    value.ready = detail::boolField(j, "ready", "ready");
}

void to_json(json& j, const StartGame&) {
    j = json::object();
}

void from_json(const json& j, StartGame&) {
    detail::asObject(j, "start_game");
}

void to_json(json& j, const Rebuy&) {
    j = json::object();
}

void from_json(const json& j, Rebuy&) {
    detail::asObject(j, "rebuy");
}

void to_json(json& j, const PlayerAction& value) {
    j = json::object();
    j["roomCode"] = value.roomCode;
    j["handId"] = value.handId;
    j["turnSeq"] = value.turnSeq;
    j["action"] = detail::actionName(value.action);
    j["amount"] = value.amount;
}

void from_json(const json& j, PlayerAction& value) {
    detail::asObject(j, "action");
    value.roomCode = detail::stringField(j, "action", "roomCode");
    detail::validateRoomCode(value.roomCode);
    value.handId = detail::uint64Field(j, "action", "handId");
    value.turnSeq = detail::uint64Field(j, "action", "turnSeq");
    value.action = detail::actionFromName(
        detail::stringField(j, "action", "action"));
    value.amount = detail::intField(j, "action", "amount", 0, 2000000000);
    if (value.action != RAISE && value.amount != 0) {
        detail::fail(ErrorCode::BadRequest,
                     "amount must be zero for fold/call actions");
    }
}

void to_json(json& j, const NextHand& value) {
    j = json::object();
    j["roomCode"] = value.roomCode;
}

void from_json(const json& j, NextHand& value) {
    detail::asObject(j, "next_hand");
    value.roomCode = detail::stringField(j, "next_hand", "roomCode");
    detail::validateRoomCode(value.roomCode);
}

void to_json(json& j, const Resume& value) {
    j = json::object();
    j["sessionToken"] = value.sessionToken;
    j["lastTableSeq"] = value.lastTableSeq;
}

void from_json(const json& j, Resume& value) {
    detail::asObject(j, "resume");
    value.sessionToken = detail::stringField(j, "resume", "sessionToken");
    detail::validateSessionToken(value.sessionToken);
    value.lastTableSeq = detail::uint64Field(j, "resume", "lastTableSeq");
}

void to_json(json& j, const Ping& value) {
    j = json::object();
    j["clientTimeMs"] = value.clientTimeMs;
}

void from_json(const json& j, Ping& value) {
    detail::asObject(j, "ping");
    value.clientTimeMs = detail::integerField(
        j, "ping", "clientTimeMs", INT64_MIN, INT64_MAX);
}

// ---------------------------------------------------------------------------
// Server -> client payloads
// ---------------------------------------------------------------------------

void to_json(json& j, const RoomSeat& value) {
    j = json::object();
    j["seat"] = value.seat;
    j["playerId"] = value.playerId;
    j["name"] = value.name;
    j["ready"] = value.ready;
    j["connected"] = value.connected;
    j["isBot"] = value.isBot;
    j["sittingOut"] = value.sittingOut;
}

void from_json(const json& j, RoomSeat& value) {
    detail::asObject(j, "room seat");
    value.seat = detail::intField(j, "room seat", "seat", 0, 8);
    value.playerId = detail::uint64Field(j, "room seat", "playerId");
    value.name = detail::stringField(j, "room seat", "name");
    detail::validatePlayerName(value.name);
    value.ready = detail::boolField(j, "room seat", "ready");
    value.connected = detail::boolField(j, "room seat", "connected");
    value.isBot = detail::boolField(j, "room seat", "isBot");
    value.sittingOut = detail::boolField(j, "room seat", "sittingOut");
}

void to_json(json& j, const RoomState& value) {
    j = json::object();
    j["roomCode"] = value.roomCode;
    j["ownerId"] = value.ownerId;
    j["phase"] = detail::phaseName(value.phase);
    j["seats"] = value.seats;
    j["config"] = value.config;
}

void from_json(const json& j, RoomState& value) {
    detail::asObject(j, "room_state");
    value.roomCode = detail::stringField(j, "room_state", "roomCode");
    detail::validateRoomCode(value.roomCode);
    value.ownerId = detail::uint64Field(j, "room_state", "ownerId");
    value.phase = detail::phaseFromName(
        detail::stringField(j, "room_state", "phase"));
    value.seats = detail::arrayField(j, "room_state", "seats")
                      .get<std::vector<RoomSeat>>();
    value.config = detail::fieldOf(j, "room_state", "config").get<RoomConfig>();

    if (value.seats.size() > static_cast<std::size_t>(value.config.maxSeats)) {
        detail::fail(ErrorCode::BadRequest,
                     "room_state contains more seats than maxSeats");
    }
    std::vector<int> seats;
    for (const RoomSeat& seat : value.seats) {
        if (seat.seat >= value.config.maxSeats) {
            detail::fail(ErrorCode::BadRequest,
                         "room_state seat index exceeds maxSeats");
        }
        if (std::find(seats.begin(), seats.end(), seat.seat) != seats.end()) {
            detail::fail(ErrorCode::BadRequest,
                         "room_state contains duplicate seat indexes");
        }
        seats.push_back(seat.seat);
    }
}

void to_json(json& j, const TableMeta& value) {
    j = json::object();
    j["roomCode"] = value.roomCode;
    j["handId"] = value.handId;
    j["tableSeq"] = value.tableSeq;
    j["turnSeq"] = value.turnSeq;
    j["deadlineRemainingMs"] = value.actionDeadlineMs;
}

void from_json(const json& j, TableMeta& value) {
    detail::asObject(j, "table meta");
    value.roomCode = detail::stringField(j, "table meta", "roomCode");
    detail::validateRoomCode(value.roomCode);
    value.handId = detail::uint64Field(j, "table meta", "handId");
    value.tableSeq = detail::uint64Field(j, "table meta", "tableSeq");
    value.turnSeq = detail::uint64Field(j, "table meta", "turnSeq");
    value.actionDeadlineMs = detail::intField(
        j, "table meta", "deadlineRemainingMs", 0, 3600000);
}

void to_json(json& j, const TableView& value) {
    j = json::object();
    j["meta"] = value.meta;
    j["table"] = value.table;
}

void from_json(const json& j, TableView& value) {
    detail::asObject(j, "table_view");
    value.meta = detail::fieldOf(j, "table_view", "meta").get<TableMeta>();
    value.table =
        detail::fieldOf(j, "table_view", "table").get<TableSnapshot>();
}

void to_json(json& j, const ActionAck& value) {
    j = json::object();
    j["requestId"] = value.requestId;
    j["tableSeq"] = value.tableSeq;
    j["turnSeq"] = value.turnSeq;
}

void from_json(const json& j, ActionAck& value) {
    detail::asObject(j, "action_ack");
    value.requestId = detail::stringField(j, "action_ack", "requestId");
    if (value.requestId.size() > 64) {
        detail::fail(ErrorCode::BadRequest, "requestId is too long");
    }
    value.tableSeq = detail::uint64Field(j, "action_ack", "tableSeq");
    value.turnSeq = detail::uint64Field(j, "action_ack", "turnSeq");
}

void to_json(json& j, const HandResult& value) {
    j = json::object();
    j["handId"] = value.handId;
    j["result"] = value.result;
    j["nextHandInMs"] = value.nextHandInMs;
}

void from_json(const json& j, HandResult& value) {
    detail::asObject(j, "hand_result");
    value.handId = detail::uint64Field(j, "hand_result", "handId");
    value.result =
        detail::fieldOf(j, "hand_result", "result").get<RoundResult>();
    value.nextHandInMs = detail::intField(
        j, "hand_result", "nextHandInMs", 0, 3600000);
}

void to_json(json& j, const PlayerEvent& value) {
    j = json::object();
    j["event"] = detail::eventName(value.event);
    j["playerId"] = value.playerId;
    j["seat"] = value.seat;
}

void from_json(const json& j, PlayerEvent& value) {
    detail::asObject(j, "player_event");
    value.event =
        detail::eventFromName(detail::stringField(j, "player_event", "event"));
    value.playerId = detail::uint64Field(j, "player_event", "playerId");
    value.seat = detail::intField(j, "player_event", "seat", -1, 8);
}

void to_json(json& j, const ErrorResponse& value) {
    j = json::object();
    j["code"] = static_cast<int>(value.code);
    j["message"] = value.message;
    if (value.requestId.has_value()) {
        j["requestId"] = *value.requestId;
    }
}

void from_json(const json& j, ErrorResponse& value) {
    detail::asObject(j, "error");
    const int code = detail::intField(j, "error", "code", 1000, 1999);
    value.code = static_cast<ErrorCode>(code);
    value.message = detail::stringField(j, "error", "message");
    if (value.message.empty() || value.message.size() > 512) {
        detail::fail(ErrorCode::BadRequest,
                     "error message must contain 1..512 characters");
    }
    value.requestId = detail::optionalStringField(j, "error", "requestId");
    if (value.requestId.has_value() && value.requestId->size() > 64) {
        detail::fail(ErrorCode::BadRequest, "requestId is too long");
    }
}

void to_json(json& j, const Pong& value) {
    j = json::object();
    j["clientTimeMs"] = value.clientTimeMs;
    j["serverTimeMs"] = value.serverTimeMs;
}

void from_json(const json& j, Pong& value) {
    detail::asObject(j, "pong");
    value.clientTimeMs = detail::integerField(
        j, "pong", "clientTimeMs", INT64_MIN, INT64_MAX);
    value.serverTimeMs = detail::integerField(
        j, "pong", "serverTimeMs", INT64_MIN, INT64_MAX);
}

void to_json(json& j, const Resync& value) {
    j = json::object();
    j["room"] = value.room;
    if (value.table.has_value()) {
        j["table"] = *value.table;
    }
    if (value.handResult.has_value()) {
        j["handResult"] = *value.handResult;
    }
}

void from_json(const json& j, Resync& value) {
    detail::asObject(j, "resync");
    value.room = detail::fieldOf(j, "resync", "room").get<RoomState>();
    value.table.reset();
    if (j.contains("table") && !j["table"].is_null()) {
        value.table = j["table"].get<TableView>();
    }
    value.handResult.reset();
    if (j.contains("handResult") && !j["handResult"].is_null()) {
        value.handResult = j["handResult"].get<HandResult>();
    }
}

} // namespace holdem::protocol

// ---------------------------------------------------------------------------
// Core DTO serializers
// ---------------------------------------------------------------------------

namespace nlohmann {

void adl_serializer<CardSnapshot>::to_json(json& j,
                                           const CardSnapshot& value) {
    j = json::object();
    j["visible"] = value.visible;
    if (value.visible) {
        j["rank"] = value.rank;
        j["suit"] = value.suit;
    }
    // 隐藏牌绝不输出 rank/suit，即使内存中残留了旧值。
}

CardSnapshot adl_serializer<CardSnapshot>::from_json(const json& j) {
    using holdem::protocol::detail::boolField;

    holdem::protocol::detail::asObject(j, "card");
    CardSnapshot value;
    value.visible = boolField(j, "card", "visible");
    if (value.visible) {
        value.rank = holdem::protocol::detail::intField(
            j, "card", "rank", 0, 12);
        value.suit = holdem::protocol::detail::intField(
            j, "card", "suit", 0, 3);
    } else {
        value.rank = -1;
        value.suit = -1;
    }
    return value;
}

void adl_serializer<HandTypeDisplayData>::to_json(
    json& j, const HandTypeDisplayData& value) {
    j = json::object();
    j["rank"] = static_cast<int>(value.rank);
    j["definingRanks"] = value.definingRanks;
    j["kickerRank"] = value.kickerRank;
    j["royalFlush"] = value.royalFlush;
}

HandTypeDisplayData adl_serializer<HandTypeDisplayData>::from_json(
    const json& j) {
    using holdem::protocol::detail::arrayField;
    using holdem::protocol::detail::intField;

    holdem::protocol::detail::asObject(j, "handType");
    HandTypeDisplayData value;
    value.rank = static_cast<HANDRANK>(
        intField(j, "handType", "rank", 0, 8));
    const json& ranks = arrayField(j, "handType", "definingRanks");
    for (const json& item : ranks) {
        if (!item.is_number_integer() && !item.is_number_unsigned()) {
            holdem::protocol::detail::fail(
                holdem::protocol::ErrorCode::BadRequest,
                "handType.definingRanks must contain integers");
        }
        const std::int64_t rank = item.get<std::int64_t>();
        if (rank < 0 || rank > 12) {
            holdem::protocol::detail::fail(
                holdem::protocol::ErrorCode::BadRequest,
                "handType.definingRanks contains an out-of-range rank");
        }
        value.definingRanks.push_back(static_cast<int>(rank));
    }
    value.kickerRank = -1;
    if (j.contains("kickerRank") && !j["kickerRank"].is_null()) {
        value.kickerRank =
            intField(j, "handType", "kickerRank", -1, 12);
    }
    value.royalFlush = holdem::protocol::detail::boolField(
        j, "handType", "royalFlush");
    return value;
}

void adl_serializer<actInfo>::to_json(json& j, const actInfo& value) {
    j = json::object();
    j["id"] = value.id;
    j["stateCode"] = value.stateCode;
    j["action"] = holdem::protocol::detail::actionName(value.act);
    j["betAmount"] = value.betAmount;
}

actInfo adl_serializer<actInfo>::from_json(const json& j) {
    using holdem::protocol::detail::intField;
    using holdem::protocol::detail::stringField;

    holdem::protocol::detail::asObject(j, "lastAction");
    actInfo value;
    value.id = intField(j, "lastAction", "id", -1, 8);
    value.stateCode = intField(j, "lastAction", "stateCode", -1, 4);
    value.act = holdem::protocol::detail::actionFromName(
        stringField(j, "lastAction", "action"));
    value.betAmount =
        intField(j, "lastAction", "betAmount", 0, 2000000000);
    return value;
}

void adl_serializer<DecisionRequest>::to_json(
    json& j, const DecisionRequest& value) {
    j = json::object();
    j["playerIndex"] = value.playerIndex;
    j["human"] = value.human;
    j["chipsToCall"] = value.chipsToCall;
    j["minRaise"] = value.minRaise;
    j["maxRaise"] = value.maxRaise;
    j["legalActions"] = json::array();
    for (ACTION action : value.legalActions) {
        j["legalActions"].push_back(
            holdem::protocol::detail::actionName(action));
    }
}

DecisionRequest adl_serializer<DecisionRequest>::from_json(const json& j) {
    using holdem::protocol::detail::actionArrayField;
    using holdem::protocol::detail::boolField;
    using holdem::protocol::detail::intField;

    holdem::protocol::detail::asObject(j, "decision");
    DecisionRequest value;
    value.playerIndex = intField(j, "decision", "playerIndex", -1, 8);
    value.human = boolField(j, "decision", "human");
    value.chipsToCall =
        intField(j, "decision", "chipsToCall", 0, 2000000000);
    value.minRaise = intField(j, "decision", "minRaise", 0, 2000000000);
    value.maxRaise = intField(j, "decision", "maxRaise", 0, 2000000000);
    value.legalActions =
        actionArrayField(j, "decision", "legalActions");
    if (value.maxRaise > 0 && value.minRaise > value.maxRaise) {
        holdem::protocol::detail::fail(
            holdem::protocol::ErrorCode::BadRequest,
            "decision minRaise exceeds maxRaise");
    }
    return value;
}

void adl_serializer<PlayerSnapshot>::to_json(
    json& j, const PlayerSnapshot& value) {
    j = json::object();
    j["index"] = value.index;
    j["name"] = value.name;
    j["position"] = value.position;
    j["chips"] = value.chips;
    j["committed"] = value.committed;
    j["folded"] = value.folded;
    j["allIn"] = value.allIn;
    j["active"] = value.active;
    j["human"] = value.human;
    j["hasLastAction"] = value.hasLastAction;
    if (value.handType.has_value()) {
        j["handType"] = *value.handType;
    }
    j["lastAction"] = value.lastAction;
    j["cards"] = value.cards;
}

PlayerSnapshot adl_serializer<PlayerSnapshot>::from_json(const json& j) {
    using holdem::protocol::detail::boolField;
    using holdem::protocol::detail::intField;
    using holdem::protocol::detail::stringField;

    holdem::protocol::detail::asObject(j, "player");
    PlayerSnapshot value;
    value.index = intField(j, "player", "index", 0, 8);
    value.name = stringField(j, "player", "name");
    holdem::protocol::detail::validatePlayerName(value.name);
    value.position = stringField(j, "player", "position");
    holdem::protocol::detail::validatePositionText(value.position);
    value.chips = intField(j, "player", "chips", 0, 2000000000);
    value.committed =
        intField(j, "player", "committed", 0, 2000000000);
    value.folded = boolField(j, "player", "folded");
    value.allIn = boolField(j, "player", "allIn");
    value.active = boolField(j, "player", "active");
    value.human = boolField(j, "player", "human");
    value.hasLastAction = boolField(j, "player", "hasLastAction");

    value.handType.reset();
    if (j.contains("handType") && !j["handType"].is_null()) {
        value.handType = j["handType"].get<HandTypeDisplayData>();
    }
    value.lastAction =
        holdem::protocol::detail::fieldOf(j, "player", "lastAction")
            .get<actInfo>();
    if (value.hasLastAction != (value.lastAction.id >= 0)) {
        holdem::protocol::detail::fail(
            holdem::protocol::ErrorCode::BadRequest,
            "player hasLastAction does not match lastAction.id");
    }

    const json& cards =
        holdem::protocol::detail::arrayField(j, "player", "cards");
    if (cards.size() != 2) {
        holdem::protocol::detail::fail(
            holdem::protocol::ErrorCode::BadRequest,
            "player must have exactly two cards");
    }
    value.cards = cards.get<std::vector<CardSnapshot>>();
    return value;
}

void adl_serializer<SidePot>::to_json(json& j, const SidePot& value) {
    j = json::object();
    j["amount"] = value.amount;
    j["eligiblePlayers"] = value.eligiblePlayers;
}

SidePot adl_serializer<SidePot>::from_json(const json& j) {
    using holdem::protocol::detail::intField;

    holdem::protocol::detail::asObject(j, "sidePot");
    SidePot value;
    value.amount = intField(j, "sidePot", "amount", 0, 2000000000);
    value.eligiblePlayers =
        holdem::protocol::detail::indexArrayField(
            j, "sidePot", "eligiblePlayers");
    return value;
}

void adl_serializer<PlayerAward>::to_json(json& j,
                                         const PlayerAward& value) {
    j = json::object();
    j["playerIndex"] = value.playerIndex;
    j["amount"] = value.amount;
}

PlayerAward adl_serializer<PlayerAward>::from_json(const json& j) {
    using holdem::protocol::detail::intField;

    holdem::protocol::detail::asObject(j, "award");
    PlayerAward value;
    value.playerIndex = intField(j, "award", "playerIndex", 0, 8);
    value.amount = intField(j, "award", "amount", 0, 2000000000);
    return value;
}

void adl_serializer<PotResult>::to_json(json& j, const PotResult& value) {
    j = json::object();
    j["amount"] = value.amount;
    j["eligiblePlayers"] = value.eligiblePlayers;
    j["winners"] = value.winners;
    j["awards"] = value.awards;
}

PotResult adl_serializer<PotResult>::from_json(const json& j) {
    using holdem::protocol::detail::intField;

    holdem::protocol::detail::asObject(j, "pot");
    PotResult value;
    value.amount = intField(j, "pot", "amount", 0, 2000000000);
    value.eligiblePlayers =
        holdem::protocol::detail::indexArrayField(
            j, "pot", "eligiblePlayers");
    value.winners =
        holdem::protocol::detail::indexArrayField(j, "pot", "winners");
    value.awards =
        holdem::protocol::detail::arrayField(j, "pot", "awards")
            .get<std::vector<PlayerAward>>();
    return value;
}

void adl_serializer<RoundResult>::to_json(json& j,
                                         const RoundResult& value) {
    j = json::object();
    j["settled"] = value.settled;
    j["humanToppedUp"] = value.humanToppedUp;
    j["pots"] = value.pots;
    j["refunds"] = value.refunds;
}

RoundResult adl_serializer<RoundResult>::from_json(const json& j) {
    using holdem::protocol::detail::boolField;

    holdem::protocol::detail::asObject(j, "roundResult");
    RoundResult value;
    value.settled = boolField(j, "roundResult", "settled");
    value.humanToppedUp = boolField(j, "roundResult", "humanToppedUp");
    value.pots = holdem::protocol::detail::arrayField(
                     j, "roundResult", "pots")
                     .get<std::vector<PotResult>>();
    value.refunds = holdem::protocol::detail::arrayField(
                        j, "roundResult", "refunds")
                        .get<std::vector<PlayerAward>>();
    return value;
}

void adl_serializer<TableSnapshot>::to_json(json& j,
                                           const TableSnapshot& value) {
    j = json::object();
    j["stateCode"] = value.stateCode;
    j["state"] = value.state;
    j["pot"] = value.pot;
    j["dealerIndex"] = value.dealerIndex;
    j["activePlayerIndex"] = value.activePlayerIndex;
    j["humanPlayerIndex"] = value.humanPlayerIndex;
    j["roundEnded"] = value.roundEnded;
    j["roundSettled"] = value.roundSettled;
    j["awaitingHumanAction"] = value.awaitingHumanAction;
    j["decision"] = value.decision;
    j["publicCards"] = value.publicCards;
    j["players"] = value.players;
    j["sidePots"] = value.sidePots;
}

TableSnapshot adl_serializer<TableSnapshot>::from_json(const json& j) {
    using holdem::protocol::detail::boolField;
    using holdem::protocol::detail::fail;
    using holdem::protocol::ErrorCode;
    using holdem::protocol::detail::intField;
    using holdem::protocol::detail::stringField;

    holdem::protocol::detail::asObject(j, "table");
    TableSnapshot value;
    value.stateCode = intField(j, "table", "stateCode", 0, 4);
    value.state = stringField(j, "table", "state");
    holdem::protocol::detail::validateStateText(value.stateCode, value.state);
    value.pot = intField(j, "table", "pot", 0, 2000000000);
    value.dealerIndex = intField(j, "table", "dealerIndex", 0, 8);
    value.activePlayerIndex =
        intField(j, "table", "activePlayerIndex", -1, 8);
    value.humanPlayerIndex =
        intField(j, "table", "humanPlayerIndex", -1, 8);
    value.roundEnded = boolField(j, "table", "roundEnded");
    value.roundSettled = boolField(j, "table", "roundSettled");
    value.awaitingHumanAction =
        boolField(j, "table", "awaitingHumanAction");
    value.decision =
        holdem::protocol::detail::fieldOf(j, "table", "decision")
            .get<DecisionRequest>();

    value.publicCards =
        holdem::protocol::detail::arrayField(j, "table", "publicCards")
            .get<std::vector<CardSnapshot>>();
    if (value.publicCards.size() > 5) {
        fail(ErrorCode::BadRequest,
             "table contains more than five public cards");
    }

    value.players =
        holdem::protocol::detail::arrayField(j, "table", "players")
            .get<std::vector<PlayerSnapshot>>();
    if (value.players.size() < 2 || value.players.size() > 9) {
        fail(ErrorCode::BadRequest,
             "table must contain 2..9 players");
    }
    int activeCount = 0;
    for (std::size_t i = 0; i < value.players.size(); ++i) {
        if (value.players[i].index != static_cast<int>(i)) {
            fail(ErrorCode::BadRequest,
                 "table player indexes must be contiguous from zero");
        }
        const bool expectedHuman =
            value.players[i].index == value.humanPlayerIndex;
        if (value.players[i].human != expectedHuman) {
            fail(ErrorCode::BadRequest,
                 "player human flag does not match humanPlayerIndex");
        }
        if (value.players[i].active) {
            ++activeCount;
            if (value.players[i].index != value.activePlayerIndex) {
                fail(ErrorCode::BadRequest,
                     "active player does not match activePlayerIndex");
            }
        }
    }
    if (value.roundEnded) {
        if (activeCount != 0) {
            fail(ErrorCode::BadRequest,
                 "roundEnded table must not contain an active player");
        }
    } else if (activeCount != 1) {
        fail(ErrorCode::BadRequest,
             "in-hand table must contain exactly one active player");
    }
    if (value.dealerIndex >= static_cast<int>(value.players.size())
        || value.activePlayerIndex >= static_cast<int>(value.players.size())
        || value.humanPlayerIndex >= static_cast<int>(value.players.size())) {
        fail(ErrorCode::BadRequest,
             "table contains an out-of-range player index");
    }

    value.sidePots =
        holdem::protocol::detail::arrayField(j, "table", "sidePots")
            .get<std::vector<SidePot>>();

    if (value.roundEnded != (value.stateCode == 4)) {
        fail(ErrorCode::BadRequest,
             "roundEnded must match stateCode 4");
    }
    if (value.roundSettled && !value.roundEnded) {
        fail(ErrorCode::BadRequest,
             "roundSettled requires roundEnded");
    }
    if (value.roundEnded && value.activePlayerIndex != -1) {
        fail(ErrorCode::BadRequest,
             "roundEnded requires activePlayerIndex == -1");
    }
    if (value.awaitingHumanAction
        && (value.roundEnded || value.humanPlayerIndex < 0
            || value.decision.playerIndex != value.humanPlayerIndex)) {
        fail(ErrorCode::BadRequest,
             "awaitingHumanAction is inconsistent with the table state");
    }
    if (value.decision.playerIndex >= 0
        && value.decision.playerIndex != value.activePlayerIndex) {
        fail(ErrorCode::BadRequest,
             "decision playerIndex must match activePlayerIndex");
    }

    return value;
}

} // namespace nlohmann
