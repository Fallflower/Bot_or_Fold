#include "holdem/server/hand_history.h"

#include "gameConfig.h"
#include "holdem/protocol/messages.h"

#include "nlohmann/json.hpp"

#include <utility>

namespace holdem::server {

namespace {

const char* modeName(GameMode mode) {
    return mode == GameMode::ShortDeck ? "short_deck" : "standard";
}

const char* seatKindName(SeatKind kind) {
    switch (kind) {
    case SeatKind::LocalHuman: return "local_human";
    case SeatKind::RemoteHuman: return "remote_human";
    case SeatKind::Bot: return "bot";
    }
    return "unknown";
}

} // namespace

HandHistory::HandHistory(std::string path) : path_(std::move(path)) {
    if (path_.empty()) return;
    out_.open(path_, std::ios::out | std::ios::app);
    enabled_ = out_.is_open();
}

HandHistory::~HandHistory() = default;

void HandHistory::record(const HandHistoryEntry& entry) {
    if (!enabled_) return;

    using nlohmann::json;
    json line;
    line["roomCode"] = entry.roomCode;
    line["handId"] = entry.handId;
    line["seed"] = entry.seed;
    line["mode"] = modeName(entry.mode);
    line["dealerIndex"] = entry.dealerIndex;

    json seats = json::array();
    for (std::size_t i = 0; i < entry.seats.size(); ++i) {
        const SeatSpec& seat = entry.seats[i];
        json item;
        item["seat"] = static_cast<int>(i);
        item["name"] = seat.name;
        item["startingChips"] = seat.chips;
        item["kind"] = seatKindName(seat.kind);
        if (i < entry.playerIds.size()) {
            item["playerId"] = entry.playerIds[i];
        }
        seats.push_back(std::move(item));
    }
    line["seats"] = std::move(seats);
    line["playerIds"] = entry.playerIds;

    json actions = json::array();
    for (const HandActionRecord& action : entry.actions) {
        json item;
        item["seat"] = action.seat;
        item["street"] = action.street;
        item["pot"] = action.pot;
        item["action"] = action2str(action.action);
        item["amount"] = action.amount;
        actions.push_back(std::move(item));
    }
    line["actions"] = std::move(actions);
    line["result"] = entry.result;
    line["finalChips"] = entry.finalChips;

    std::lock_guard<std::mutex> lock(mutex_);
    out_ << line.dump() << '\n';
    out_.flush();
}

} // namespace holdem::server
