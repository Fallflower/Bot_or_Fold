#include "holdem/server/room.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <utility>

namespace holdem::server {

namespace {

constexpr int kBigBlind = 2;

int remainingMs(TimePoint until, TimePoint now) {
    if (until <= now) return 0;
    return static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(until - now)
            .count());
}

} // namespace

Room::Room(std::string code, PlayerId ownerId, const std::string& ownerName,
           protocol::RoomConfig config, RoomOptions options, SendFn send,
           NowFn now)
    : code_(std::move(code)),
      ownerId_(ownerId),
      config_(config),
      options_(std::move(options)),
      send_(std::move(send)),
      now_(std::move(now)) {
    if (config_.maxSeats < 2 || config_.maxSeats > 9) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::BadRequest,
            "room maxSeats must be between 2 and 9");
    }
    if (config_.startingChips < 2) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::BadRequest,
            "starting chips must cover the big blind");
    }
    // 引擎的筹码/底池仍使用 int；9 人桌总和必须远低于 INT_MAX。
    if (config_.startingChips > 100000000) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::BadRequest,
            "starting chips exceed the supported maximum");
    }
    if (ownerId_ == kNoPlayer) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::BadRequest,
            "room owner must be a real player");
    }
    seats_.resize(static_cast<std::size_t>(config_.maxSeats));
    for (Seat& seat : seats_) {
        seat.chips = config_.startingChips;
    }
    members_.emplace(ownerId_, ownerName);
}

Room::~Room() = default;

std::int64_t Room::tableChipTotal() const {
    std::int64_t total = 0;
    for (const Seat& seat : seats_) {
        if (seat.playerId != kNoPlayer) total += seat.chips;
    }
    for (const auto& entry : chipStacks_) {
        total += entry.second;
    }
    return total;
}

int Room::seatOf(PlayerId playerId) const {
    if (playerId == kNoPlayer) return -1;
    for (std::size_t i = 0; i < seats_.size(); ++i) {
        if (seats_[i].playerId == playerId) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool Room::hasMember(PlayerId playerId) const {
    return playerId != kNoPlayer
        && members_.find(playerId) != members_.end();
}

bool Room::canJoin(PlayerId playerId) const {
    if (closed_) return false;
    if (hasMember(playerId)) return true;
    if (static_cast<int>(members_.size()) >= config_.maxSeats) return false;
    return std::any_of(
        seats_.begin(), seats_.end(),
        [](const Seat& seat) { return seat.playerId == kNoPlayer; });
}

int Room::seatedHumanCount() const {
    int count = 0;
    for (const Seat& seat : seats_) {
        if (seat.playerId != kNoPlayer && !seat.isBot) ++count;
    }
    return count;
}

void Room::requireMember(PlayerId playerId) const {
    if (members_.find(playerId) == members_.end()) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::Unauthorized,
            "player is not a member of this room");
    }
}

void Room::requireSeatingPhase() const {
    if (phase_ != protocol::RoomPhase::Waiting
        && phase_ != protocol::RoomPhase::Settled) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "seats can only change between hands");
    }
}

Room::Seat& Room::seatAt(PlayerId playerId) {
    const int index = seatOf(playerId);
    if (index < 0) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "player is not seated");
    }
    return seats_[static_cast<std::size_t>(index)];
}

const Room::Seat* Room::seatAt(PlayerId playerId) const {
    const int index = seatOf(playerId);
    return index < 0 ? nullptr : &seats_[static_cast<std::size_t>(index)];
}

void Room::clearSeat(int index) {
    Seat& seat = seats_[static_cast<std::size_t>(index)];
    if (seat.playerId != kNoPlayer && !seat.isBot) {
        chipStacks_[seat.playerId] = seat.chips;
    }
    seat.playerId = kNoPlayer;
    seat.name.clear();
    seat.ready = false;
    seat.connected = true;
    seat.isBot = false;
    seat.sittingOut = false;
    seat.chips = config_.startingChips;
    seat.disconnectedAt.reset();
}

void Room::join(PlayerId playerId, const std::string& name) {
    if (closed_) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::RoomNotFound, "room is closed");
    }
    if (members_.find(playerId) != members_.end()) {
        return;
    }
    if (static_cast<int>(members_.size()) >= config_.maxSeats) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::RoomFull, "room is full");
    }
    const bool hasEmptySeat = std::any_of(
        seats_.begin(), seats_.end(),
        [](const Seat& seat) { return seat.playerId == kNoPlayer; });
    if (!hasEmptySeat) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::RoomFull, "room has no empty seat");
    }
    members_.emplace(playerId, name);
    disconnectedMembers_.erase(playerId);
    sendState();
}

void Room::leave(PlayerId playerId) {
    requireMember(playerId);
    if (phase_ == protocol::RoomPhase::InHand) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "cannot leave the room during a hand");
    }

    const int index = seatOf(playerId);
    if (index >= 0) {
        clearSeat(index);
    }
    members_.erase(playerId);
    disconnectedMembers_.erase(playerId);
    // 保留 cooldowns_：离开后重新加入同一房间不能重置换座/准备冷却。
    chipStacks_.erase(playerId);

    if (ownerId_ == playerId) {
        ownerId_ = kNoPlayer;
        for (const Seat& seat : seats_) {
            if (seat.playerId != kNoPlayer && !seat.isBot
                && members_.find(seat.playerId) != members_.end()) {
                ownerId_ = seat.playerId;
                break;
            }
        }
        if (ownerId_ == kNoPlayer && !members_.empty()) {
            ownerId_ = members_.begin()->first;
        }
    }

    if (members_.empty()) {
        closed_ = true;
        phase_ = protocol::RoomPhase::Closed;
        return;
    }
    sendState();
}

void Room::autoSeatOwner() {
    if (seatOf(ownerId_) >= 0) return;
    const auto ownerName = members_.find(ownerId_);
    if (ownerName == members_.end()) return;
    for (Seat& seat : seats_) {
        if (seat.playerId != kNoPlayer) continue;
        seat.playerId = ownerId_;
        seat.name = ownerName->second;
        seat.ready = true;
        seat.connected = true;
        seat.isBot = false;
        seat.sittingOut = false;
        seat.chips = config_.startingChips;
        seat.disconnectedAt.reset();
        return;
    }
}

void Room::sit(PlayerId playerId, int seatIndex) {
    requireMember(playerId);
    requireSeatingPhase();
    if (seatIndex < 0 || seatIndex >= config_.maxSeats) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::BadRequest, "seat index is out of range");
    }

    const int current = seatOf(playerId);
    if (current == seatIndex) {
        return;
    }
    if (current >= 0 && seats_[static_cast<std::size_t>(current)].ready) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "cancel ready before switching seats");
    }

    const TimePoint now = this->now();
    Cooldowns& cooldowns = cooldowns_[playerId];
    if (cooldowns.lastSeatChange.has_value()
        && now < *cooldowns.lastSeatChange + options_.seatSwitchCooldown) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::RateLimited,
            "seat switch cooldown: "
                + std::to_string(remainingMs(
                      *cooldowns.lastSeatChange
                          + options_.seatSwitchCooldown,
                      now))
                + " ms remaining");
    }

    Seat& target = seats_[static_cast<std::size_t>(seatIndex)];
    if (target.playerId != kNoPlayer) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::SeatTaken, "target seat is occupied");
    }

    const auto stored = chipStacks_.find(playerId);
    const int chips = current >= 0
        ? seats_[static_cast<std::size_t>(current)].chips
        : (stored != chipStacks_.end() ? stored->second
                                       : config_.startingChips);
    if (current >= 0) {
        clearSeat(current);
    }

    target.playerId = playerId;
    target.name = members_.at(playerId);
    target.ready = false;
    target.connected = true;
    target.isBot = false;
    target.sittingOut = chips < kBigBlind;
    target.chips = chips;
    target.disconnectedAt.reset();
    // 入座后由 seat.chips 作为唯一余额来源，避免与离座存档重复计账。
    chipStacks_.erase(playerId);
    cooldowns.lastSeatChange = now;
    sendState();
}

void Room::stand(PlayerId playerId) {
    requireMember(playerId);
    requireSeatingPhase();
    const int index = seatOf(playerId);
    if (index < 0) return;
    if (seats_[static_cast<std::size_t>(index)].ready) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "cancel ready before standing");
    }
    clearSeat(index);
    // 站起不重置 lastSeatChange，防止“站起再坐下”绕过 1s 换座冷却。
    sendState();
}

void Room::setReady(PlayerId playerId, bool ready) {
    requireMember(playerId);
    requireSeatingPhase();
    const int index = seatOf(playerId);
    if (index < 0) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "sit down before getting ready");
    }

    Seat& seat = seats_[static_cast<std::size_t>(index)];
    if (ready && seat.sittingOut) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "re-buy before getting ready");
    }
    if (seat.ready == ready) {
        return;
    }

    const TimePoint now = this->now();
    Cooldowns& cooldowns = cooldowns_[playerId];
    if (ready) {
        if (cooldowns.readyCancelledAt.has_value()
            && now < *cooldowns.readyCancelledAt + options_.reReadyCooldown) {
            throw protocol::ProtocolError(
                protocol::ErrorCode::RateLimited,
                "ready cooldown: "
                    + std::to_string(remainingMs(
                          *cooldowns.readyCancelledAt
                              + options_.reReadyCooldown,
                          now))
                    + " ms remaining");
        }
        seat.ready = true;
        cooldowns.readySetAt = now;
        cooldowns.readyCancelledAt.reset();
    } else {
        if (cooldowns.readySetAt.has_value()
            && now < *cooldowns.readySetAt + options_.readyCancelCooldown) {
            throw protocol::ProtocolError(
                protocol::ErrorCode::RateLimited,
                "ready cancel cooldown: "
                    + std::to_string(remainingMs(
                          *cooldowns.readySetAt
                              + options_.readyCancelCooldown,
                          now))
                    + " ms remaining");
        }
        seat.ready = false;
        cooldowns.readySetAt.reset();
        cooldowns.readyCancelledAt = now;
    }
    sendState();
}

void Room::startGame(PlayerId playerId) {
    requireMember(playerId);
    if (playerId != ownerId_) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::Unauthorized,
            "only the room owner can start the game");
    }
    if (phase_ != protocol::RoomPhase::Waiting) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "the room is not waiting to start");
    }
    prepareExplicitStart();
    startHand(now());
}

void Room::nextHand(PlayerId playerId) {
    requireMember(playerId);
    if (playerId != ownerId_) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::Unauthorized,
            "only the room owner can start the next hand");
    }
    if (phase_ != protocol::RoomPhase::Settled) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "the current hand has not settled");
    }
    phase_ = protocol::RoomPhase::Waiting;
    prepareExplicitStart();
    startHand(now());
}

void Room::rebuy(PlayerId playerId) {
    requireMember(playerId);
    requireSeatingPhase();
    const int index = seatOf(playerId);
    if (index < 0) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "sit down before re-buying");
    }
    Seat& seat = seats_[static_cast<std::size_t>(index)];
    if (!seat.sittingOut && seat.chips >= kBigBlind) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "re-buy is only available after sitting out");
    }
    if (tableChipTotal() - seat.chips + config_.startingChips
        > options_.maxTableChips) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::RoomFull,
            "table chip limit would be exceeded");
    }
    seat.chips = config_.startingChips;
    seat.sittingOut = false;
    seat.ready = false;
    sendState();
}

void Room::fillBots() {
    if (!config_.fillWithBots) return;
    for (std::size_t i = 0; i < seats_.size(); ++i) {
        Seat& seat = seats_[i];
        if (seat.playerId != kNoPlayer) continue;
        seat.playerId = kBotIdBase + static_cast<PlayerId>(i);
        seat.name = "Bot " + std::to_string(i + 1);
        seat.ready = true;
        seat.connected = true;
        seat.isBot = true;
        seat.chips = config_.startingChips;
        seat.disconnectedAt.reset();
    }
}

bool Room::canStart() const {
    const Seat* owner = seatAt(ownerId_);
    if (owner == nullptr || !owner->connected || !owner->ready
        || owner->sittingOut || owner->chips < kBigBlind) {
        return false;
    }
    int humans = 0;
    for (const Seat& seat : seats_) {
        if (seat.playerId == kNoPlayer || seat.isBot) continue;
        if (seat.sittingOut) continue;
        ++humans;
        if (!seat.connected || !seat.ready || seat.chips < kBigBlind) return false;
    }
    return humans >= 2;
}

void Room::prepareExplicitStart() {
    const Room& self = *this;
    const Seat* owner = self.seatAt(ownerId_);
    if (owner == nullptr || !owner->connected || !owner->ready
        || owner->sittingOut || owner->chips < kBigBlind) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "the room owner must be seated and ready");
    }

    int readyHumans = 0;
    std::vector<PlayerId> removed;
    for (const auto& member : members_) {
        const PlayerId playerId = member.first;
        if (playerId == ownerId_) {
            ++readyHumans;
            continue;
        }
        const Seat* seat = self.seatAt(playerId);
        if (seat != nullptr && seat->sittingOut) {
            // 坐出玩家保留在房间中，等待手动重买。
            continue;
        }
        if (seat == nullptr || !seat->connected || !seat->ready
            || seat->chips < kBigBlind) {
            removed.push_back(playerId);
            continue;
        }
        ++readyHumans;
    }
    if (readyHumans < 2) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "at least two connected, ready players are required");
    }
    for (PlayerId playerId : removed) {
        removeMemberForStart(playerId);
    }
}

void Room::removeMemberForStart(PlayerId playerId) {
    const int index = seatOf(playerId);
    if (index >= 0) {
        clearSeat(index);
    }
    members_.erase(playerId);
    disconnectedMembers_.erase(playerId);
    chipStacks_.erase(playerId);
    cooldowns_.erase(playerId);
}

void Room::startHand(TimePoint now) {
    // 先验证真人条件，再补 Bot；失败的开局不应把空座位改成 Bot。
    if (!canStart()) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "at least two connected, ready players are required");
    }

    const int emptySeats = config_.fillWithBots
        ? static_cast<int>(std::count_if(
              seats_.begin(), seats_.end(),
              [](const Seat& seat) { return seat.playerId == kNoPlayer; }))
        : 0;
    if (tableChipTotal()
            + static_cast<std::int64_t>(emptySeats) * config_.startingChips
        > options_.maxTableChips) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::RoomFull,
            "table chip limit would be exceeded");
    }
    fillBots();

    // Bot 每手补码；真人筹码不足时已在结算后坐出，需手动重买。
    std::int64_t totalChips = tableChipTotal();
    for (Seat& seat : seats_) {
        if (seat.playerId == kNoPlayer || seat.sittingOut) continue;
        if (!seat.isBot) continue;
        const int needed = config_.startingChips - seat.chips;
        if (needed <= 0) continue;
        if (totalChips + needed > options_.maxTableChips) continue;
        seat.chips += needed;
        totalChips += needed;
    }

    std::vector<SeatSpec> specs;
    std::vector<PlayerId> playerIds;
    for (const Seat& seat : seats_) {
        if (seat.playerId == kNoPlayer || seat.sittingOut) continue;
        specs.push_back({seat.name, seat.chips,
                         seat.isBot ? SeatKind::Bot
                                    : SeatKind::RemoteHuman});
        playerIds.push_back(seat.playerId);
    }
    if (specs.size() < 2 || specs.size() > 9) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "table must contain 2..9 seats");
    }

    const std::uint64_t handId = handNumber_ + 1;
    const int dealerIndex =
        static_cast<int>(handNumber_ % specs.size());

    TableRules rules;
    rules.initialChips = config_.startingChips;
    rules.smallBlind = 1;
    rules.bigBlind = 2;
    rules.topUpBotsEachHand = true;
    // 在线房间的真人破产必须留给 Room 标记 sittingOut，由玩家手动 rebuy；
    // 引擎的自动补码只保留给离线/本地人类路径。
    rules.autoRebuyLocalOnBust = false;
    rules.autoRebuyRemoteOnBust = false;

    TableConfig tableConfig;
    tableConfig.roomCode = code_;
    tableConfig.mode = config_.mode;
    tableConfig.rules = rules;
    tableConfig.seats = std::move(specs);
    tableConfig.playerIds = std::move(playerIds);
    tableConfig.dealerIndex = dealerIndex;
    tableConfig.handId = handId;
    tableConfig.seed = options_.seedBase + handNumber_;
    tableConfig.actionTimeout = options_.actionTimeout;
    tableConfig.botActionDelay = options_.botActionDelay;
    tableConfig.nextHandInMs =
        static_cast<int>(options_.nextHandDelay.count());
    tableConfig.history = options_.history;

    auto table = std::make_unique<TableActor>(
        std::move(tableConfig),
        [this](PlayerId id, const protocol::Envelope& envelope) {
            sendEnvelope(id, envelope);
        },
        [this](const TableResult& result) { onTableSettled(result); });

    phase_ = protocol::RoomPhase::InHand;
    settledAt_.reset();
    nextHandAt_.reset();
    lastHandResult_.reset();
    sendState();

    try {
        table->start(now);
    } catch (...) {
        phase_ = protocol::RoomPhase::Waiting;
        sendState();
        throw;
    }
    table_ = std::move(table);
    ++handNumber_;
}

void Room::onTableSettled(const TableResult& result) {
    for (std::size_t i = 0; i < result.playerIds.size(); ++i) {
        const int index = seatOf(result.playerIds[i]);
        if (index >= 0 && i < result.chips.size()) {
            Seat& seat = seats_[static_cast<std::size_t>(index)];
            seat.chips = result.chips[i];
            if (!seat.isBot && seat.chips < kBigBlind) {
                seat.sittingOut = true;
                seat.ready = false;
            }
        }
    }
    protocol::HandResult handResult;
    handResult.handId = table_ ? table_->handId() : handNumber_;
    handResult.result = result.result;
    handResult.nextHandInMs = static_cast<int>(options_.nextHandDelay.count());
    lastHandResult_ = std::move(handResult);

    phase_ = protocol::RoomPhase::Settled;
    settledAt_ = now();
    nextHandAt_ = *settledAt_ + options_.nextHandDelay;
    sendState();
}

void Room::submitAction(PlayerId playerId, std::uint64_t handId,
                        std::uint64_t turnSeq, ACTION action, int amount,
                        const std::string& requestId) {
    requireMember(playerId);
    if (phase_ != protocol::RoomPhase::InHand || !table_) {
        // 结算后仍把请求交给 TableActor 做 ACK 重放；非重复请求
        // 会由它返回 InvalidRoomState。
        if (phase_ == protocol::RoomPhase::Settled && table_) {
            table_->submitAction(playerId, handId, turnSeq, action, amount,
                                 requestId, now());
            return;
        }
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "no hand is in progress");
    }
    table_->submitAction(playerId, handId, turnSeq, action, amount,
                         requestId, now());
}

void Room::disconnect(PlayerId playerId) {
    const int index = seatOf(playerId);
    if (index < 0) {
        if (hasMember(playerId)) {
            disconnectedMembers_[playerId] = now();
        }
        return;
    }
    Seat& seat = seats_[static_cast<std::size_t>(index)];
    if (seat.isBot) return;
    seat.connected = false;
    seat.disconnectedAt = now();
    sendState();
}

void Room::reconnect(PlayerId playerId) {
    disconnectedMembers_.erase(playerId);
    const int index = seatOf(playerId);
    if (index < 0) return;
    Seat& seat = seats_[static_cast<std::size_t>(index)];
    seat.connected = true;
    seat.disconnectedAt.reset();
    sendState();
}

void Room::tick(TimePoint now) {
    // 离房后为防绕过冷却而保留的条目，在全部期限结束后回收，
    // 避免长寿房间随历史身份数无限增长。
    for (auto it = cooldowns_.begin(); it != cooldowns_.end();) {
        if (hasMember(it->first)) {
            ++it;
            continue;
        }
        const Cooldowns& cooldowns = it->second;
        const bool seatActive = cooldowns.lastSeatChange.has_value()
            && now < *cooldowns.lastSeatChange + options_.seatSwitchCooldown;
        const bool cancelActive = cooldowns.readySetAt.has_value()
            && now < *cooldowns.readySetAt + options_.readyCancelCooldown;
        const bool readyActive = cooldowns.readyCancelledAt.has_value()
            && now < *cooldowns.readyCancelledAt + options_.reReadyCooldown;
        if (seatActive || cancelActive || readyActive) {
            ++it;
        } else {
            it = cooldowns_.erase(it);
        }
    }

    if (table_ && phase_ == protocol::RoomPhase::InHand) {
        try {
            table_->tick(now);
        } catch (const std::exception&) {
            // 房间调度必须继续运行；下一 tick 会重试超时/托管动作。
        }
    }

    if (phase_ != protocol::RoomPhase::InHand) {
        std::vector<PlayerId> expired;
        for (const Seat& seat : seats_) {
            if (seat.playerId == kNoPlayer || seat.isBot || seat.connected) {
                continue;
            }
            if (seat.disconnectedAt.has_value()
                && now >= *seat.disconnectedAt + options_.reconnectGrace) {
                expired.push_back(seat.playerId);
            }
        }
        for (const auto& entry : disconnectedMembers_) {
            if (now >= entry.second + options_.reconnectGrace) {
                expired.push_back(entry.first);
            }
        }
        // 宽限期结束视为离开房间：这里必须真正移出成员并转移房主，
        // 否则房间/会话会无限保留，断线房主也会让房间永久无法开局。
        for (PlayerId playerId : expired) {
            if (!hasMember(playerId)) continue;
            try {
                leave(playerId);
            } catch (const std::exception&) {
                // 单个成员移除失败不能阻断房间调度。
            }
            if (closed_) break;
        }
    }

    if (phase_ == protocol::RoomPhase::Settled && nextHandAt_.has_value()
        && now >= *nextHandAt_) {
        if (canStart()) {
            phase_ = protocol::RoomPhase::Waiting;
            try {
                startHand(now);
            } catch (const std::exception&) {
                phase_ = protocol::RoomPhase::Waiting;
                nextHandAt_.reset();
                sendState();
            }
        } else {
            phase_ = protocol::RoomPhase::Waiting;
            nextHandAt_.reset();
            sendState();
        }
    }
}

protocol::RoomState Room::state() const {
    protocol::RoomState state;
    state.roomCode = code_;
    state.ownerId = ownerId_;
    state.phase = phase_;
    state.config = config_;
    state.seats.reserve(seats_.size());
    for (std::size_t i = 0; i < seats_.size(); ++i) {
        const Seat& seat = seats_[i];
        if (seat.playerId == kNoPlayer) continue;
        protocol::RoomSeat view;
        view.seat = static_cast<int>(i);
        view.playerId = seat.playerId;
        view.name = seat.name;
        view.ready = seat.ready;
        view.connected = seat.connected;
        view.isBot = seat.isBot;
        view.sittingOut = seat.sittingOut;
        state.seats.push_back(std::move(view));
    }
    return state;
}

protocol::RoomState Room::removedState() const {
    protocol::RoomState state;
    state.roomCode = code_;
    state.ownerId = kNoPlayer;
    state.phase = protocol::RoomPhase::Closed;
    state.config = config_;
    return state;
}

std::optional<protocol::TableView> Room::tableViewFor(
    PlayerId playerId) const {
    if (!table_) return std::nullopt;
    return table_->tableViewFor(playerId);
}

void Room::sendEnvelope(PlayerId playerId, protocol::Envelope envelope) {
    if (send_ && playerId != kNoPlayer) {
        send_(playerId, std::move(envelope));
    }
}

void Room::sendState() {
    const protocol::RoomState roomState = state();
    const protocol::Envelope envelope =
        protocol::makeMessage(protocol::message_type::roomState, roomState);
    for (const auto& member : members_) {
        sendEnvelope(member.first, envelope);
    }
}

} // namespace holdem::server
