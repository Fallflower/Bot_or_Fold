#ifndef HOLDEM_SERVER_ROOM_H
#define HOLDEM_SERVER_ROOM_H

#include "holdem/protocol/messages.h"
#include "holdem/server/table.h"
#include "holdem/server/types.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace holdem::server {

class Room {
public:
    using SendFn = std::function<void(PlayerId, const protocol::Envelope&)>;

    Room(std::string code, PlayerId ownerId, const std::string& ownerName,
         protocol::RoomConfig config, RoomOptions options, SendFn send,
         NowFn now = defaultNow);
    ~Room();

    Room(const Room&) = delete;
    Room& operator=(const Room&) = delete;

    const std::string& code() const { return code_; }
    protocol::RoomPhase phase() const { return phase_; }
    PlayerId ownerId() const { return ownerId_; }
    bool closed() const { return closed_; }
    int seatOf(PlayerId playerId) const;
    int seatedHumanCount() const;
    bool hasMember(PlayerId playerId) const;
    // 非破坏性入房预检：已在本房、容量和空位。
    bool canJoin(PlayerId playerId) const;

    // 房间成员（含未入座）操作。
    void join(PlayerId playerId, const std::string& name);
    void leave(PlayerId playerId);
    // 建房后把房主放到第一个空座并设为已准备；不会自动发送 room_state。
    void autoSeatOwner();
    // 被开局移除的成员收到的终态视图。
    protocol::RoomState removedState() const;

    // 入座/换座：未准备玩家可在 Waiting/Settled 阶段换到空座位；
    // 每次成功入座或换座后 1s 内不可再次操作。
    void sit(PlayerId playerId, int seat);
    void stand(PlayerId playerId);

    // 准备：准备后 1s 内不可取消；取消后 2s 内不可再次准备。
    void setReady(PlayerId playerId, bool ready);

    void startGame(PlayerId playerId);
    void nextHand(PlayerId playerId);
    // 坐出后手动重买：恢复到初始筹码并取消坐出，需要重新准备。
    void rebuy(PlayerId playerId);
    void submitAction(PlayerId playerId, std::uint64_t handId,
                      std::uint64_t turnSeq, ACTION action, int amount,
                      const std::string& requestId);

    void disconnect(PlayerId playerId);
    void reconnect(PlayerId playerId);
    void tick(TimePoint now);

    protocol::RoomState state() const;
    std::optional<protocol::TableView> tableViewFor(PlayerId playerId) const;
    // 最近一手结算结果；重连 resync 时补发，避免丢失结算画面。
    std::optional<protocol::HandResult> lastHandResult() const { return lastHandResult_; }

private:
    struct Seat {
        PlayerId playerId = kNoPlayer;
        std::string name;
        bool ready = false;
        bool connected = true;
        bool isBot = false;
        bool sittingOut = false;
        int chips = 0;
        std::optional<TimePoint> disconnectedAt;
    };

    struct Cooldowns {
        std::optional<TimePoint> lastSeatChange;
        std::optional<TimePoint> readySetAt;
        std::optional<TimePoint> readyCancelledAt;
    };

    void requireMember(PlayerId playerId) const;
    void requireSeatingPhase() const;
    Seat& seatAt(PlayerId playerId);
    const Seat* seatAt(PlayerId playerId) const;
    void clearSeat(int index);
    void fillBots();
    bool canStart() const;
    // 房主显式开局前校验房主状态，并移除未入座/未准备/未连接的成员。
    void prepareExplicitStart();
    void removeMemberForStart(PlayerId playerId);
    void startHand(TimePoint now);
    void onTableSettled(const TableResult& result);
    void sendState();
    void sendEnvelope(PlayerId playerId, protocol::Envelope envelope);
    std::int64_t tableChipTotal() const;
    TimePoint now() const { return now_(); }

    std::string code_;
    PlayerId ownerId_ = kNoPlayer;
    protocol::RoomConfig config_;
    RoomOptions options_;
    SendFn send_;
    NowFn now_;

    std::vector<Seat> seats_;
    std::unordered_map<PlayerId, std::string> members_;
    std::unordered_map<PlayerId, Cooldowns> cooldowns_;
    // 尚未入座就断线的成员；宽限期到期后从房间移除。
    std::unordered_map<PlayerId, TimePoint> disconnectedMembers_;
    // 玩家离座/断线坐出时保留筹码，重新入座不会重置为初始筹码。
    std::unordered_map<PlayerId, int> chipStacks_;
    protocol::RoomPhase phase_ = protocol::RoomPhase::Waiting;
    bool closed_ = false;

    std::unique_ptr<TableActor> table_;
    std::uint64_t handNumber_ = 0;
    std::optional<TimePoint> settledAt_;
    std::optional<TimePoint> nextHandAt_;
    std::optional<protocol::HandResult> lastHandResult_;
};

} // namespace holdem::server

#endif
