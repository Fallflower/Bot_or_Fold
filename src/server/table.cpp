#include "holdem/server/table.h"

#include "assistant.h"
#include "gameSession.h"

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <utility>

namespace holdem::server {

namespace {

protocol::ErrorCode mapGameError(const Error& error) {
    switch (error.code()) {
    case 6: return protocol::ErrorCode::IllegalAction;
    case 7: return protocol::ErrorCode::InvalidRoomState;
    case 8: return protocol::ErrorCode::NotYourTurn;
    case 10: return protocol::ErrorCode::InvalidAmount;
    case 11: return protocol::ErrorCode::NotYourTurn;
    default: return protocol::ErrorCode::IllegalAction;
    }
}

int remainingMs(TimePoint deadline, TimePoint now) {
    if (deadline == TimePoint::max() || deadline <= now) return 0;
    return static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now)
            .count());
}

} // namespace

TableActor::TableActor(TableConfig config, SendFn send, SettledFn onSettled)
    : config_(std::move(config)),
      send_(std::move(send)),
      onSettled_(std::move(onSettled)) {
    if (config_.seats.size() != config_.playerIds.size()) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::BadRequest,
            "table seats and playerIds must have the same size");
    }
    if (config_.seats.size() < 2 || config_.seats.size() > 9) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::BadRequest,
            "table must contain 2..9 seats");
    }
    if (config_.dealerIndex < 0
        || config_.dealerIndex >= static_cast<int>(config_.seats.size())) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::BadRequest,
            "dealer index is out of range");
    }
    std::vector<PlayerId> ids = config_.playerIds;
    std::sort(ids.begin(), ids.end());
    if (std::any_of(ids.begin(), ids.end(),
                    [](PlayerId id) { return id == kNoPlayer; })) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::BadRequest,
            "every table seat needs a player id");
    }
    if (std::adjacent_find(ids.begin(), ids.end()) != ids.end()) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::BadRequest,
            "table player ids must be unique");
    }
}

TableActor::~TableActor() = default;

void TableActor::start(TimePoint now) {
    if (inHand_) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "a hand is already in progress");
    }

    session_ = makeGameSession(
        config_.mode, config_.rules, config_.seats,
        config_.dealerIndex, config_.seed);
    inHand_ = true;
    settled_ = false;
    activeSeat_ = -1;
    tableSeq_ = 0;
    turnSeq_ = 0;
    latestNow_ = now;
    settledResult_ = {};
    actionHistory_.clear();
    recentAcks_.clear();
    ackOrder_.clear();

    applyStateChange(now);
    broadcast(now);
}

int TableActor::seatForPlayer(PlayerId playerId) const {
    for (std::size_t i = 0; i < config_.playerIds.size(); ++i) {
        if (config_.playerIds[i] == playerId) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void TableActor::applyStateChange(TimePoint now) {
    const int newActive = session_->activeSeat();
    if (newActive != activeSeat_) {
        activeSeat_ = newActive;
        ++turnSeq_;
    }
    ++tableSeq_;

    if (session_->isEnd()) {
        settleHand();
        return;
    }
    setTimers(now);
}

void TableActor::settleHand() {
    settledResult_ = session_->settleRound();
    const TableSnapshot finalView = session_->snapshotForSeat(-1);

    TableResult result;
    result.result = settledResult_;
    result.playerIds = config_.playerIds;
    result.chips.reserve(finalView.players.size());
    for (const PlayerSnapshot& player : finalView.players) {
        result.chips.push_back(player.chips);
    }

    if (config_.history) {
        HandHistoryEntry entry;
        entry.roomCode = config_.roomCode;
        entry.handId = config_.handId;
        entry.seed = config_.seed;
        entry.mode = config_.mode;
        entry.dealerIndex = config_.dealerIndex;
        entry.seats = config_.seats;
        entry.playerIds = config_.playerIds;
        entry.actions = actionHistory_;
        entry.result = settledResult_;
        entry.finalChips = result.chips;
        config_.history->record(entry);
    }

    inHand_ = false;
    settled_ = true;
    activeSeat_ = -1;
    actionDeadline_ = TimePoint::max();
    botActionAt_ = TimePoint::max();

    if (onSettled_) {
        onSettled_(result);
    }
}

void TableActor::setTimers(TimePoint now) {
    actionDeadline_ = TimePoint::max();
    botActionAt_ = TimePoint::max();
    if (activeSeat_ < 0 || session_->isEnd()) return;

    if (session_->seatKind(activeSeat_) == SeatKind::Bot) {
        botActionAt_ = now + config_.botActionDelay;
    } else {
        actionDeadline_ = now + config_.actionTimeout;
    }
}

protocol::TableView TableActor::makeView(int seat) const {
    protocol::TableView view;
    view.meta.roomCode = config_.roomCode;
    view.meta.handId = config_.handId;
    view.meta.tableSeq = tableSeq_;
    view.meta.turnSeq = turnSeq_;
    view.table = session_->snapshotForSeat(seat);
    if (inHand_ && !settled_ && view.table.activePlayerIndex == seat) {
        view.meta.actionDeadlineMs = remainingMs(actionDeadline_, latestNow_);
    }
    return view;
}

void TableActor::sendEnvelope(PlayerId playerId,
                              protocol::Envelope envelope) {
    if (playerId == kNoPlayer || !send_) return;
    send_(playerId, std::move(envelope));
}

void TableActor::recordAction(int seat, int street, int pot,
                              ACTION action, int amount) {
    actionHistory_.push_back(HandActionRecord{seat, street, pot, action, amount});
}

void TableActor::sendAck(PlayerId playerId, const std::string& requestId,
                         const protocol::ActionAck& ack) {
    sendEnvelope(
        playerId,
        protocol::makeMessage(protocol::message_type::actionAck, ack,
                              requestId));
}

std::string TableActor::ackKey(PlayerId playerId,
                               const std::string& requestId) {
    return std::to_string(playerId) + ":" + requestId;
}

void TableActor::rememberAck(PlayerId playerId, const std::string& requestId,
                             const protocol::ActionAck& ack) {
    if (requestId.empty()) return;
    const std::string key = ackKey(playerId, requestId);
    if (recentAcks_.find(key) != recentAcks_.end()) return;
    recentAcks_.emplace(key, ack);
    ackOrder_.push_back(key);
    while (ackOrder_.size() > 64) {
        recentAcks_.erase(ackOrder_.front());
        ackOrder_.pop_front();
    }
}

void TableActor::broadcast(TimePoint now) {
    latestNow_ = now;
    for (std::size_t seat = 0; seat < config_.seats.size(); ++seat) {
        if (session_->seatKind(static_cast<int>(seat)) == SeatKind::Bot) {
            continue;
        }
        const PlayerId playerId = config_.playerIds[seat];
        protocol::TableView view = makeView(static_cast<int>(seat));
        sendEnvelope(playerId,
                     protocol::makeMessage(protocol::message_type::tableView,
                                           view));
    }

    if (settled_) {
        protocol::HandResult result;
        result.handId = config_.handId;
        result.result = settledResult_;
        result.nextHandInMs = config_.nextHandInMs;
        for (std::size_t seat = 0; seat < config_.seats.size(); ++seat) {
            if (session_->seatKind(static_cast<int>(seat)) == SeatKind::Bot) {
                continue;
            }
            sendEnvelope(
                config_.playerIds[seat],
                protocol::makeMessage(protocol::message_type::handResult,
                                      result));
        }
    }
}

void TableActor::tick(TimePoint now) {
    latestNow_ = now;
    if (!inHand_ || settled_ || !session_ || activeSeat_ < 0) return;

    try {
        if (session_->seatKind(activeSeat_) == SeatKind::Bot) {
            if (now < botActionAt_) return;
            const int actingSeat = activeSeat_;
            const TableSnapshot before = session_->snapshotForSeat(-1);
            session_->advanceBot();
            const TableSnapshot after = session_->snapshotForSeat(-1);
            if (actingSeat >= 0
                && actingSeat < static_cast<int>(after.players.size())) {
                const PlayerSnapshot& player =
                    after.players[static_cast<std::size_t>(actingSeat)];
                if (player.hasLastAction) {
                    recordAction(actingSeat, before.stateCode, before.pot,
                                 player.lastAction.act,
                                 player.lastAction.betAmount);
                }
            }
            applyStateChange(now);
            broadcast(now);
            return;
        }

        if (now < actionDeadline_) return;
        const TableSnapshot activeView =
            session_->snapshotForSeat(activeSeat_);
        const int actingSeat = activeSeat_;
        const ACTION action =
            activeView.decision.chipsToCall == 0 ? CALL : FOLD;
        session_->submitActionForSeat(actingSeat, {action, 0});
        recordAction(actingSeat, activeView.stateCode, activeView.pot,
                     action, 0);
        applyStateChange(now);
        broadcast(now);
    } catch (const std::exception&) {
        // 内部自动动作失败时不要卡死调度线程；稍后重试。
        if (session_ && activeSeat_ >= 0
            && session_->seatKind(activeSeat_) == SeatKind::Bot) {
            botActionAt_ = now + config_.botActionDelay;
        } else {
            actionDeadline_ = now + config_.actionTimeout;
        }
    }
}

void TableActor::submitAction(PlayerId playerId, std::uint64_t handId,
                              std::uint64_t turnSeq, ACTION action,
                              int amount, const std::string& requestId,
                              TimePoint now) {
    // ACK 重放必须先于“本手已结束/已结算”的状态检查，否则最后一个
    // 动作在结算后重传只能拿到 InvalidRoomState。
    if (!requestId.empty()) {
        const auto duplicate =
            recentAcks_.find(ackKey(playerId, requestId));
        if (duplicate != recentAcks_.end()) {
            sendAck(playerId, requestId, duplicate->second);
            return;
        }
    }

    if (!session_ || !inHand_ || settled_) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::InvalidRoomState,
            "no hand is in progress");
    }

    const int seat = seatForPlayer(playerId);
    if (seat < 0) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::NotYourTurn,
            "player is not seated at this table");
    }
    if (handId != config_.handId) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::StaleTurn,
            "action references an old hand");
    }

    if (turnSeq != turnSeq_) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::StaleTurn,
            "action references an old turn");
    }
    if (activeSeat_ != seat
        || session_->seatKind(seat) == SeatKind::Bot) {
        throw protocol::ProtocolError(
            protocol::ErrorCode::NotYourTurn,
            "it is not this player's turn");
    }

    const TableSnapshot before = session_->snapshotForSeat(-1);
    try {
        session_->submitActionForSeat(seat, {action, amount});
    } catch (const Error& error) {
        throw protocol::ProtocolError(mapGameError(error), error.what());
    }
    recordAction(seat, before.stateCode, before.pot, action, amount);

    latestNow_ = now;
    applyStateChange(now);

    const protocol::ActionAck ack{requestId, tableSeq_, turnSeq_};
    rememberAck(playerId, requestId, ack);
    sendAck(playerId, requestId, ack);
    broadcast(now);
}

std::optional<protocol::TableView> TableActor::tableViewFor(
    PlayerId playerId) const {
    if (!session_) return std::nullopt;
    const int seat = seatForPlayer(playerId);
    if (seat < 0) return std::nullopt;
    return makeView(seat);
}

} // namespace holdem::server
