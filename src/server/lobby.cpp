#include "holdem/server/lobby.h"

#include <chrono>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace holdem::server {

Lobby::Lobby(LobbyOptions options, SendFn send, NowFn now)
    : options_(std::move(options)),
      send_(std::move(send)),
      now_(std::move(now)),
      rng_(std::random_device{}()) {
    if (!now_) now_ = defaultNow;
}

Lobby::~Lobby() = default;

void Lobby::handle(std::uint64_t connectionId,
                   const protocol::Envelope& envelope) {
    std::lock_guard<std::mutex> lock(mutex_);
    try {
        if (envelope.type == protocol::message_type::hello) {
            handleHello(connectionId, envelope);
            return;
        }
        if (envelope.type == protocol::message_type::resume) {
            handleResume(connectionId, envelope);
            return;
        }

        const auto bound = connectionToPlayer_.find(connectionId);
        if (bound == connectionToPlayer_.end()) {
            throw protocol::ProtocolError(
                protocol::ErrorCode::Unauthorized,
                "send hello or resume first");
        }
        const auto session = sessions_.find(bound->second);
        if (session == sessions_.end()) {
            throw protocol::ProtocolError(
                protocol::ErrorCode::Unauthorized,
                "unknown session");
        }
        dispatch(connectionId, session->second, envelope);
    } catch (const protocol::ProtocolError& error) {
        sendError(connectionId, error.code(), error.what(), envelope.id);
    } catch (const std::exception& error) {
        sendError(connectionId, protocol::ErrorCode::Internal, error.what(),
                  envelope.id);
    }
}

void Lobby::handleHello(std::uint64_t connectionId,
                        const protocol::Envelope& envelope) {
    if (connectionToPlayer_.find(connectionId) != connectionToPlayer_.end()) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::BadRequest,
            "connection is already authenticated");
    }
    const protocol::Hello hello =
        protocol::parsePayload<protocol::Hello>(
            envelope, protocol::message_type::hello);

    Session session;
    session.id = nextPlayerId_++;
    do {
        session.token = makeToken();
    } while (tokenToPlayer_.find(session.token) != tokenToPlayer_.end());
    session.nickname = hello.nickname;
    session.connectionId = connectionId;

    const PlayerId playerId = session.id;
    const std::string token = session.token;
    sessions_.emplace(playerId, std::move(session));
    tokenToPlayer_.emplace(token, playerId);
    connectionToPlayer_.emplace(connectionId, playerId);

    protocol::HelloOk response;
    response.playerId = playerId;
    response.sessionToken = token;
    response.serverVersion = options_.serverVersion;
    sendToConnection(
        connectionId,
        protocol::makeMessage(protocol::message_type::helloOk, response,
                              envelope.id));
}

void Lobby::handleResume(std::uint64_t connectionId,
                         const protocol::Envelope& envelope) {
    const protocol::Resume resume =
        protocol::parsePayload<protocol::Resume>(
            envelope, protocol::message_type::resume);

    const auto token = tokenToPlayer_.find(resume.sessionToken);
    if (token == tokenToPlayer_.end()) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::Unauthorized, "unknown session token");
    }
    const PlayerId playerId = token->second;

    const auto bound = connectionToPlayer_.find(connectionId);
    if (bound != connectionToPlayer_.end() && bound->second != playerId) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::BadRequest,
            "connection is bound to another player");
    }

    const auto sessionIt = sessions_.find(playerId);
    if (sessionIt == sessions_.end()) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::Unauthorized, "unknown session");
    }
    Session& session = sessionIt->second;

    if (session.connectionId != 0
        && session.connectionId != connectionId) {
        connectionToPlayer_.erase(session.connectionId);
    }
    session.connectionId = connectionId;
    connectionToPlayer_[connectionId] = playerId;

    Room* room = roomFor(session);
    if (room != nullptr) {
        room->reconnect(playerId);
        protocol::Resync resync;
        resync.room = room->state();
        resync.table = room->tableViewFor(playerId);
        sendToConnection(
            connectionId,
            protocol::makeMessage(protocol::message_type::resync, resync,
                                  envelope.id));
        return;
    }

    // 会话仍在，但当前不在房间：确认身份，客户端可继续建房/加入。
    session.roomCode.clear();
    protocol::HelloOk response;
    response.playerId = playerId;
    response.sessionToken = session.token;
    response.serverVersion = options_.serverVersion;
    sendToConnection(
        connectionId,
        protocol::makeMessage(protocol::message_type::helloOk, response,
                              envelope.id));
}

void Lobby::dispatch(std::uint64_t connectionId, Session& session,
                     const protocol::Envelope& envelope) {
    const std::string& type = envelope.type;
    if (type == protocol::message_type::createRoom) {
        createRoom(session,
                   protocol::parsePayload<protocol::CreateRoom>(
                       envelope, protocol::message_type::createRoom),
                   envelope.id);
        return;
    }
    if (type == protocol::message_type::joinRoom) {
        joinRoom(session,
                 protocol::parsePayload<protocol::JoinRoom>(
                     envelope, protocol::message_type::joinRoom),
                 envelope.id);
        return;
    }

    Room* room = roomFor(session);
    if (room == nullptr) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::RoomNotFound, "not in a room");
    }

    if (type == protocol::message_type::sit) {
        const protocol::Sit message =
            protocol::parsePayload<protocol::Sit>(
                envelope, protocol::message_type::sit);
        room->sit(session.id, message.seat);
        return;
    }
    if (type == protocol::message_type::stand) {
        (void)protocol::parsePayload<protocol::Stand>(
            envelope, protocol::message_type::stand);
        room->stand(session.id);
        return;
    }
    if (type == protocol::message_type::ready) {
        const protocol::Ready message =
            protocol::parsePayload<protocol::Ready>(
                envelope, protocol::message_type::ready);
        room->setReady(session.id, message.ready);
        return;
    }
    if (type == protocol::message_type::startGame) {
        (void)protocol::parsePayload<protocol::StartGame>(
            envelope, protocol::message_type::startGame);
        room->startGame(session.id);
        return;
    }
    if (type == protocol::message_type::rebuy) {
        (void)protocol::parsePayload<protocol::Rebuy>(
            envelope, protocol::message_type::rebuy);
        room->rebuy(session.id);
        return;
    }
    if (type == protocol::message_type::action) {
        const protocol::PlayerAction message =
            protocol::parsePayload<protocol::PlayerAction>(
                envelope, protocol::message_type::action);
        if (message.roomCode != session.roomCode) {
            throw protocol::ProtocolError(
                protocol::ErrorCode::RoomNotFound,
                "action references a different room");
        }
        room->submitAction(session.id, message.handId, message.turnSeq,
                           message.action, message.amount, envelope.id);
        return;
    }
    if (type == protocol::message_type::nextHand) {
        const protocol::NextHand message =
            protocol::parsePayload<protocol::NextHand>(
                envelope, protocol::message_type::nextHand);
        if (message.roomCode != session.roomCode) {
            throw protocol::ProtocolError(
                protocol::ErrorCode::RoomNotFound,
                "next_hand references a different room");
        }
        room->nextHand(session.id);
        return;
    }
    if (type == protocol::message_type::ping) {
        const protocol::Ping message =
            protocol::parsePayload<protocol::Ping>(
                envelope, protocol::message_type::ping);
        const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::system_clock::now()
                                   .time_since_epoch())
                               .count();
        protocol::Pong response;
        response.clientTimeMs = message.clientTimeMs;
        response.serverTimeMs = static_cast<std::int64_t>(nowMs);
        sendToConnection(
            connectionId,
            protocol::makeMessage(protocol::message_type::pong, response,
                                  envelope.id));
        return;
    }

    throw protocol::ProtocolError(
        protocol::ErrorCode::BadRequest,
        "unknown message type '" + type + "'");
}

void Lobby::createRoom(Session& session,
                       const protocol::CreateRoom& message,
                       const std::string& requestId) {
    leaveCurrentRoom(session);
    if (rooms_.size() >= options_.maxRooms) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::RoomFull, "server room limit reached");
    }

    std::string code;
    do {
        code = makeRoomCode();
    } while (rooms_.find(code) != rooms_.end());

    RoomOptions roomOptions = options_.roomOptions;
    roomOptions.seedBase = rng_();

    auto room = std::make_unique<Room>(
        code, session.id, session.nickname, message.config, roomOptions,
        [this](PlayerId playerId, const protocol::Envelope& envelope) {
            sendToPlayer(playerId, envelope);
        },
        now_);

    Room* roomPtr = room.get();
    session.roomCode = code;
    rooms_.emplace(code, std::move(room));

    sendToPlayer(
        session.id,
        protocol::makeMessage(protocol::message_type::roomState,
                              roomPtr->state(), requestId));
}

void Lobby::joinRoom(Session& session, const protocol::JoinRoom& message,
                     const std::string& requestId) {
    (void)requestId;
    if (session.roomCode == message.roomCode) {
        return;
    }
    const auto target = rooms_.find(message.roomCode);
    if (target == rooms_.end()) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::RoomNotFound, "room does not exist");
    }
    leaveCurrentRoom(session);
    target->second->join(session.id, session.nickname);
    session.roomCode = message.roomCode;
}

void Lobby::leaveCurrentRoom(Session& session) {
    if (session.roomCode.empty()) return;
    const auto target = rooms_.find(session.roomCode);
    if (target != rooms_.end()) {
        target->second->leave(session.id);
    }
    session.roomCode.clear();
}

Room* Lobby::roomFor(const Session& session) const {
    if (session.roomCode.empty()) return nullptr;
    const auto room = rooms_.find(session.roomCode);
    return room == rooms_.end() ? nullptr : room->second.get();
}

void Lobby::sendToPlayer(PlayerId playerId,
                         const protocol::Envelope& envelope) {
    const auto session = sessions_.find(playerId);
    if (session == sessions_.end()) return;
    if (session->second.connectionId == 0) return;
    sendToConnection(session->second.connectionId, envelope);
}

void Lobby::sendToConnection(std::uint64_t connectionId,
                             const protocol::Envelope& envelope) {
    if (send_) send_(connectionId, envelope);
}

void Lobby::sendError(std::uint64_t connectionId,
                      protocol::ErrorCode code, const std::string& message,
                      const std::string& requestId) {
    protocol::ErrorResponse error;
    error.code = code;
    error.message = message;
    if (!requestId.empty()) error.requestId = requestId;
    sendToConnection(
        connectionId,
        protocol::makeMessage(protocol::message_type::error, error,
                              requestId));
}

void Lobby::disconnect(std::uint64_t connectionId) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto bound = connectionToPlayer_.find(connectionId);
    if (bound == connectionToPlayer_.end()) return;
    const PlayerId playerId = bound->second;
    connectionToPlayer_.erase(bound);

    const auto session = sessions_.find(playerId);
    if (session == sessions_.end()) return;
    if (session->second.connectionId != connectionId) return;
    session->second.connectionId = 0;
    if (Room* room = roomFor(session->second)) {
        room->disconnect(playerId);
    }
}

void Lobby::tick(TimePoint now) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> closed;
    for (auto& entry : rooms_) {
        try {
            entry.second->tick(now);
        } catch (const std::exception&) {
            // 单个房间异常不能影响其他房间的调度。
        }
        if (entry.second->closed()) {
            closed.push_back(entry.first);
        }
    }
    for (const std::string& code : closed) {
        rooms_.erase(code);
        for (auto& entry : sessions_) {
            if (entry.second.roomCode == code) {
                entry.second.roomCode.clear();
            }
        }
    }
}

std::size_t Lobby::roomCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return rooms_.size();
}

std::size_t Lobby::sessionCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return sessions_.size();
}

std::string Lobby::makeToken() {
    std::ostringstream stream;
    stream << std::hex << std::setfill('0')
           << std::setw(16) << (rng_() & 0xFFFFFFFFFFFFFFFFULL)
           << std::setw(16) << (rng_() & 0xFFFFFFFFFFFFFFFFULL);
    return stream.str();
}

std::string Lobby::makeRoomCode() {
    static constexpr char kAlphabet[] =
        "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    constexpr std::size_t kAlphabetSize = sizeof(kAlphabet) - 1;
    std::string code;
    code.reserve(6);
    for (int i = 0; i < 6; ++i) {
        code.push_back(kAlphabet[rng_() % kAlphabetSize]);
    }
    return code;
}

} // namespace holdem::server
