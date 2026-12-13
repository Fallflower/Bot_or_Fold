#ifndef HOLDEM_SERVER_LOBBY_H
#define HOLDEM_SERVER_LOBBY_H

#include "holdem/protocol/messages.h"
#include "holdem/server/room.h"
#include "holdem/server/types.h"
#include "holdem/version.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <mutex>
#include <string>
#include <unordered_map>

namespace holdem::server {

struct LobbyOptions {
    RoomOptions roomOptions;
    std::size_t maxRooms = 100;
    // 断线会话在离开房间后保留的时长；到期后 token 失效。
    std::chrono::milliseconds sessionTtl{60000};
    std::string serverVersion = holdem::kVersion;
};

class Lobby {
public:
    using SendFn = std::function<void(std::uint64_t connectionId,
                                      const protocol::Envelope&)>;

    Lobby(LobbyOptions options, SendFn send, NowFn now = defaultNow);
    ~Lobby();

    Lobby(const Lobby&) = delete;
    Lobby& operator=(const Lobby&) = delete;

    void handle(std::uint64_t connectionId,
                const protocol::Envelope& envelope);
    void disconnect(std::uint64_t connectionId);
    void tick(TimePoint now);

    std::size_t roomCount() const;
    std::size_t sessionCount() const;
    // 该连接是否已完成 hello/resume 认证。
    bool authenticated(std::uint64_t connectionId) const;

private:
    struct Session {
        PlayerId id = kNoPlayer;
        std::string token;
        std::string nickname;
        std::uint64_t connectionId = 0;
        std::string roomCode;
        std::optional<TimePoint> disconnectedAt;
    };

    void handleHello(std::uint64_t connectionId,
                     const protocol::Envelope& envelope);
    void handleResume(std::uint64_t connectionId,
                      const protocol::Envelope& envelope);
    void dispatch(std::uint64_t connectionId, Session& session,
                  const protocol::Envelope& envelope);
    void createRoom(Session& session, const protocol::CreateRoom& message,
                    const std::string& requestId);
    void joinRoom(Session& session, const protocol::JoinRoom& message,
                  const std::string& requestId);
    void leaveCurrentRoom(Session& session);
    void reconcileRoomMembers(Room& room);
    Room* roomFor(const Session& session) const;
    void sendToPlayer(PlayerId playerId, const protocol::Envelope& envelope);
    void sendToConnection(std::uint64_t connectionId,
                          const protocol::Envelope& envelope);
    void sendError(std::uint64_t connectionId, protocol::ErrorCode code,
                   const std::string& message,
                   const std::string& requestId);
    std::string makeToken();
    std::string makeRoomCode();

    LobbyOptions options_;
    SendFn send_;
    NowFn now_;
    mutable std::mutex mutex_;

    std::unordered_map<PlayerId, Session> sessions_;
    std::unordered_map<std::uint64_t, PlayerId> connectionToPlayer_;
    std::unordered_map<std::string, PlayerId> tokenToPlayer_;
    std::unordered_map<std::string, std::unique_ptr<Room>> rooms_;
    PlayerId nextPlayerId_ = 1;
};

} // namespace holdem::server

#endif
