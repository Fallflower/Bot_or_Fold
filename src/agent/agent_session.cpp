#include "holdem/agent/agent_session.h"

#include "gameState.h"
#include "handType.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <functional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace holdem::agent {

namespace {

using client::RemoteView;
using client::SessionPhase;
using Clock = std::chrono::steady_clock;

constexpr auto kPollInterval = std::chrono::milliseconds(25);
constexpr auto kConnectTimeout = std::chrono::seconds(5);
constexpr auto kRoomTimeout = std::chrono::seconds(5);
constexpr auto kActTimeout = std::chrono::seconds(5);
constexpr auto kRoomOpTimeout = std::chrono::seconds(3);

json makeError(const std::string& message,
               std::optional<int> code = std::nullopt) {
    json error = json::object();
    error["message"] = message;
    if (code.has_value()) error["code"] = *code;
    return error;
}

json cardText(const CardSnapshot& card) {
    static constexpr char kRanks[] = "23456789TJQKA";
    static constexpr char kSuits[] = "cdhs";
    if (!card.visible || card.rank < 0 || card.rank >= 13
        || card.suit < 0 || card.suit >= 4) {
        return "??";
    }
    return std::string(1, kRanks[card.rank]) + kSuits[card.suit];
}

std::string actionName(ACTION action) {
    switch (action) {
    case FOLD: return "fold";
    case CALL: return "call";
    case RAISE: return "raise";
    }
    return "unknown";
}

std::string streetName(int stateCode) {
    static constexpr const char* kNames[] = {
        "preflop", "flop", "turn", "river", "end"};
    if (stateCode < 0 || stateCode > 4) return "unknown";
    return kNames[stateCode];
}

std::string handRankName(HANDRANK rank) {
    switch (rank) {
    case HIGH_CARD: return "high_card";
    case ONE_PAIR: return "pair";
    case TWO_PAIR: return "two_pair";
    case THREE_OF_A_KIND: return "three_of_a_kind";
    case STRAIGHT: return "straight";
    case FLUSH: return "flush";
    case FULL_HOUSE: return "full_house";
    case FOUR_OF_A_KIND: return "four_of_a_kind";
    case STRAIGHT_FLUSH: return "straight_flush";
    }
    return "unknown";
}

std::string roomPhaseName(protocol::RoomPhase phase) {
    switch (phase) {
    case protocol::RoomPhase::Waiting: return "waiting";
    case protocol::RoomPhase::InHand: return "in_hand";
    case protocol::RoomPhase::Settled: return "settled";
    case protocol::RoomPhase::Closed: return "closed";
    }
    return "unknown";
}

std::string sessionPhaseName(const RemoteView& view) {
    if (view.phase == SessionPhase::Disconnected) return "disconnected";
    if (view.phase == SessionPhase::Connecting) return "connecting";
    if (view.phase == SessionPhase::Reconnecting) return "reconnecting";
    if (view.phase == SessionPhase::Lobby) return "lobby";
    if (view.table.has_value()) {
        if (view.table->table.awaitingHumanAction) return "my_turn";
        if (view.table->table.roundEnded) return "hand_over";
        return "in_hand";
    }
    if (view.room.has_value()) {
        if (view.room->phase == protocol::RoomPhase::Waiting) return "waiting";
        if (view.room->phase == protocol::RoomPhase::Settled) return "settled";
        if (view.room->phase == protocol::RoomPhase::Closed) return "closed";
        return "in_hand";
    }
    return "in_room";
}

bool hasLegal(const DecisionRequest& decision, ACTION action) {
    return std::find(decision.legalActions.begin(),
                     decision.legalActions.end(), action)
        != decision.legalActions.end();
}

const protocol::RoomSeat* findOwnSeat(const RemoteView& view) {
    if (!view.room.has_value()) return nullptr;
    for (const protocol::RoomSeat& seat : view.room->seats) {
        if (seat.playerId == view.playerId) return &seat;
    }
    return nullptr;
}

// 自动选座：优先选项里的首选座位，否则取编号最小的空座。
int pickEmptySeat(const protocol::RoomState& room, int preferred) {
    std::vector<bool> occupied(static_cast<std::size_t>(room.config.maxSeats),
                               false);
    for (const protocol::RoomSeat& seat : room.seats) {
        if (seat.seat >= 0 && seat.seat < room.config.maxSeats) {
            occupied[static_cast<std::size_t>(seat.seat)] = true;
        }
    }
    if (preferred >= 0 && preferred < room.config.maxSeats
        && !occupied[static_cast<std::size_t>(preferred)]) {
        return preferred;
    }
    for (int i = 0; i < room.config.maxSeats; ++i) {
        if (!occupied[static_cast<std::size_t>(i)]) return i;
    }
    return -1;
}

// 与服务端 Room::canStart 的真人条件保持一致（筹码检查留给服务端）。
bool roomCanStart(const protocol::RoomState& room) {
    const protocol::RoomSeat* owner = nullptr;
    int humans = 0;
    for (const protocol::RoomSeat& seat : room.seats) {
        if (seat.playerId == room.ownerId) owner = &seat;
        if (seat.isBot || seat.sittingOut) continue;
        ++humans;
        if (!seat.connected || !seat.ready) return false;
    }
    if (owner == nullptr || !owner->connected || !owner->ready
        || owner->sittingOut) {
        return false;
    }
    return humans >= 2;
}

} // namespace

struct AgentSession::Impl {
    client::RemoteSession session;
    ConnectOptions options;
    bool wanted = false;
    bool autoSeatActive = true;
    bool autoReadyActive = true;
    Clock::time_point nextReconnect{};
    Clock::time_point nextAuto{};

    // 本手行动日志：按桌上广播的 table_seq 增量重建，用于向模型提供
    // “自上次决策以来发生了什么”。只在表索引（紧凑座位号）上工作。
    std::uint64_t trackedHandId = 0;
    std::uint64_t trackedTableSeq = 0;
    int prevActiveIndex = -1;
    bool trackedFromStart = false;
    json actionLog = json::array();
    // 最近一次已经通过 wait() 的 hand_result 事件报告给模型的手号。
    // 结算可能发生在 act() 等待 ACK 期间，因此不能只看 wait() 开始时的快照。
    std::uint64_t lastReportedResultHand = 0;

    void resetTracked() {
        trackedHandId = 0;
        trackedTableSeq = 0;
        prevActiveIndex = -1;
        trackedFromStart = false;
        actionLog = json::array();
        lastReportedResultHand = 0;
    }

    void observe(const RemoteView& view) {
        if (!view.table.has_value()) return;
        const protocol::TableView& tv = *view.table;
        const TableSnapshot& table = tv.table;
        if (tv.meta.handId != trackedHandId) {
            trackedHandId = tv.meta.handId;
            trackedTableSeq = tv.meta.tableSeq;
            prevActiveIndex = table.activePlayerIndex;
            trackedFromStart = tv.meta.tableSeq <= 1;
            actionLog = json::array();
            return;
        }
        if (tv.meta.tableSeq <= trackedTableSeq) return;
        // 跳过了中间广播（例如断线重连或长时间未观察），行动日志不再完整。
        if (tv.meta.tableSeq > trackedTableSeq + 1) trackedFromStart = false;
        if (prevActiveIndex >= 0
            && prevActiveIndex < static_cast<int>(table.players.size())) {
            const PlayerSnapshot& actor =
                table.players[static_cast<std::size_t>(prevActiveIndex)];
            if (actor.hasLastAction) {
                json entry = json::object();
                entry["street"] = streetName(actor.lastAction.stateCode);
                entry["index"] = prevActiveIndex;
                entry["name"] = actor.name;
                entry["action"] = actionName(actor.lastAction.act);
                entry["amount"] = actor.lastAction.betAmount;
                actionLog.push_back(std::move(entry));
            }
        }
        trackedTableSeq = tv.meta.tableSeq;
        prevActiveIndex = table.activePlayerIndex;
    }

    // 本街已投入筹码。快照里的 committed 是整手累计投入（跨四条街），
    // 仅翻前与“本街投入”一致；翻后由本手行动日志按当前街累加。
    int streetCommitted(const TableSnapshot& table, int index) const {
        if (index < 0
            || index >= static_cast<int>(table.players.size())) {
            return 0;
        }
        if (table.stateCode == 0) {
            return table.players[static_cast<std::size_t>(index)].committed;
        }
        int sum = 0;
        const std::string& street = table.state;
        for (const json& entry : actionLog) {
            if (entry.value("index", -1) != index) continue;
            if (entry.value("street", std::string()) != street) continue;
            if (entry.value("action", std::string()) == "fold") continue;
            sum += entry.value("amount", 0);
        }
        return sum;
    }

    json decisionJson(const TableSnapshot& table,
                      const PlayerSnapshot& mine) const {
        const DecisionRequest& decision = table.decision;
        json result = json::object();
        result["toCall"] = decision.chipsToCall;
        result["canCheck"] =
            hasLegal(decision, CALL) && decision.chipsToCall == 0;
        json legal = json::array();
        for (ACTION action : decision.legalActions) {
            legal.push_back(actionName(action));
        }
        result["legalActions"] = legal;
        if (hasLegal(decision, RAISE)) {
            const int committed = streetCommitted(table, mine.index);
            json raise = json::object();
            raise["minPutIn"] = decision.minRaise;
            raise["maxPutIn"] = decision.maxRaise;
            raise["minRaiseTo"] = committed + decision.minRaise;
            raise["maxRaiseTo"] = committed + decision.maxRaise;
            raise["amountNote"] =
                "holdem_act 'amount' = total chips put into the pot by this "
                "action (call + raise part); 'raise_to' = your total "
                "commitment on this street after the raise";
            result["raise"] = std::move(raise);
        }
        return result;
    }

    json resultJson(const RemoteView& view) const {
        if (!view.handResult.has_value()) return nullptr;
        const protocol::HandResult& hand = *view.handResult;
        json out = json::object();
        out["handId"] = hand.handId;
        out["nextHandInMs"] = hand.nextHandInMs;
        out["settled"] = hand.result.settled;
        json pots = json::array();
        const auto nameFor = [&](int index) -> std::string {
            if (view.table.has_value()
                && index >= 0
                && index < static_cast<int>(view.table->table.players.size())) {
                return view.table->table.players[static_cast<std::size_t>(index)]
                    .name;
            }
            return {};
        };
        for (const PotResult& pot : hand.result.pots) {
            json pj = json::object();
            pj["amount"] = pot.amount;
            pj["eligibleIndices"] = pot.eligiblePlayers;
            pj["winnerIndices"] = pot.winners;
            json awards = json::array();
            for (const PlayerAward& award : pot.awards) {
                json aj = json::object();
                aj["index"] = award.playerIndex;
                aj["amount"] = award.amount;
                const std::string name = nameFor(award.playerIndex);
                if (!name.empty()) aj["name"] = name;
                awards.push_back(std::move(aj));
            }
            pj["awards"] = std::move(awards);
            pots.push_back(std::move(pj));
        }
        out["pots"] = std::move(pots);
        json refunds = json::array();
        for (const PlayerAward& refund : hand.result.refunds) {
            json rj = json::object();
            rj["index"] = refund.playerIndex;
            rj["amount"] = refund.amount;
            const std::string name = nameFor(refund.playerIndex);
            if (!name.empty()) rj["name"] = name;
            refunds.push_back(std::move(rj));
        }
        out["refunds"] = std::move(refunds);
        return out;
    }

    json stateJson(const RemoteView& view) const {
        json j = json::object();
        j["connected"] = view.phase != SessionPhase::Disconnected;
        j["phase"] = sessionPhaseName(view);
        j["myTurn"] = view.table.has_value()
            && view.table->table.awaitingHumanAction;
        j["playerId"] = view.playerId;
        j["name"] = view.playerName;
        j["roomCode"] = view.roomCode;

        const protocol::RoomSeat* own = findOwnSeat(view);
        if (view.room.has_value()) {
            json room = json::object();
            room["code"] = view.room->roomCode;
            room["phase"] = roomPhaseName(view.room->phase);
            room["ownerPlayerId"] = view.room->ownerId;
            room["isOwner"] = view.room->ownerId == view.playerId;
            json config = json::object();
            config["mode"] = view.room->config.mode == GameMode::ShortDeck
                ? "short_deck"
                : "standard";
            config["maxSeats"] = view.room->config.maxSeats;
            config["startingChips"] = view.room->config.startingChips;
            config["fillWithBots"] = view.room->config.fillWithBots;
            room["config"] = std::move(config);
            json seats = json::array();
            for (const protocol::RoomSeat& seat : view.room->seats) {
                json sj = json::object();
                sj["seat"] = seat.seat;
                sj["playerId"] = seat.playerId;
                sj["name"] = seat.name;
                sj["isBot"] = seat.isBot;
                sj["ready"] = seat.ready;
                sj["connected"] = seat.connected;
                sj["sittingOut"] = seat.sittingOut;
                sj["isMe"] = seat.playerId == view.playerId;
                seats.push_back(std::move(sj));
            }
            room["seats"] = std::move(seats);
            j["room"] = std::move(room);
        } else {
            j["room"] = nullptr;
        }

        if (own != nullptr) {
            json me = json::object();
            me["seated"] = true;
            me["seat"] = own->seat;
            me["name"] = own->name;
            me["isOwner"] = view.room.has_value()
                && view.room->ownerId == view.playerId;
            me["ready"] = own->ready;
            me["sittingOut"] = own->sittingOut;
            me["connected"] = own->connected;
            j["me"] = std::move(me);
        } else {
            j["me"] = json{{"seated", false}};
        }

        if (view.table.has_value()) {
            const protocol::TableView& tv = *view.table;
            const TableSnapshot& table = tv.table;
            json hand = json::object();
            hand["handId"] = tv.meta.handId;
            hand["tableSeq"] = tv.meta.tableSeq;
            hand["turnSeq"] = tv.meta.turnSeq;
            hand["street"] = table.state;
            hand["pot"] = table.pot;
            hand["dealerIndex"] = table.dealerIndex;
            hand["activeIndex"] = table.activePlayerIndex;
            hand["roundEnded"] = table.roundEnded;
            if (table.awaitingHumanAction) {
                hand["actionDeadlineMs"] = session.remainingActionMs();
            } else {
                hand["actionDeadlineMs"] = nullptr;
            }
            json board = json::array();
            for (const CardSnapshot& card : table.publicCards) {
                board.push_back(cardText(card));
            }
            hand["board"] = std::move(board);
            json sidePots = json::array();
            for (const SidePot& sidePot : table.sidePots) {
                sidePots.push_back(
                    {{"amount", sidePot.amount},
                     {"eligibleIndices", sidePot.eligiblePlayers}});
            }
            hand["sidePots"] = std::move(sidePots);

            json players = json::array();
            for (std::size_t i = 0; i < table.players.size(); ++i) {
                const PlayerSnapshot& player = table.players[i];
                json pj = json::object();
                pj["index"] = static_cast<int>(i);
                pj["name"] = player.name;
                pj["position"] = player.position;
                pj["stack"] = player.chips;
                pj["committedThisStreet"] =
                    streetCommitted(table, static_cast<int>(i));
                pj["committedTotal"] = player.committed;
                pj["folded"] = player.folded;
                pj["allIn"] = player.allIn;
                pj["active"] = player.active;
                pj["isMe"] =
                    static_cast<int>(i) == table.humanPlayerIndex;
                json cards = json::array();
                for (const CardSnapshot& card : player.cards) {
                    cards.push_back(cardText(card));
                }
                pj["cards"] = std::move(cards);
                if (player.handType.has_value()) {
                    pj["handType"] = handRankName(player.handType->rank);
                } else {
                    pj["handType"] = nullptr;
                }
                if (player.hasLastAction) {
                    pj["lastAction"] = {
                        {"street", streetName(player.lastAction.stateCode)},
                        {"action", actionName(player.lastAction.act)},
                        {"amount", player.lastAction.betAmount}};
                } else {
                    pj["lastAction"] = nullptr;
                }
                players.push_back(std::move(pj));
            }
            hand["players"] = std::move(players);

            const int myIndex = table.humanPlayerIndex;
            if (myIndex >= 0
                && myIndex < static_cast<int>(table.players.size())) {
                const PlayerSnapshot& mine =
                    table.players[static_cast<std::size_t>(myIndex)];
                json me = json::object();
                me["index"] = myIndex;
                me["position"] = mine.position;
                me["stack"] = mine.chips;
                me["committedThisStreet"] = streetCommitted(table, myIndex);
                me["committedTotal"] = mine.committed;
                me["folded"] = mine.folded;
                me["allIn"] = mine.allIn;
                json cards = json::array();
                for (const CardSnapshot& card : mine.cards) {
                    cards.push_back(cardText(card));
                }
                me["cards"] = std::move(cards);
                if (mine.handType.has_value()) {
                    me["handType"] = handRankName(mine.handType->rank);
                } else {
                    me["handType"] = nullptr;
                }
                if (table.awaitingHumanAction) {
                    me["decision"] = decisionJson(table, mine);
                } else {
                    me["decision"] = nullptr;
                }
                hand["me"] = std::move(me);
            } else {
                hand["me"] = nullptr;
            }

            json since = json::array();
            int lastOwn = -1;
            for (int i = 0; i < static_cast<int>(actionLog.size()); ++i) {
                if (actionLog[static_cast<std::size_t>(i)].value("index", -1)
                    == myIndex) {
                    lastOwn = i;
                }
            }
            for (int i = lastOwn + 1;
                 i < static_cast<int>(actionLog.size()); ++i) {
                since.push_back(actionLog[static_cast<std::size_t>(i)]);
            }
            hand["sinceLastTurn"] = std::move(since);
            hand["actionLog"] = actionLog;
            hand["actionLogComplete"] = trackedFromStart;
            j["hand"] = std::move(hand);
        } else {
            j["hand"] = nullptr;
        }

        j["lastResult"] = resultJson(view);
        if (view.lastError.has_value()) {
            j["lastError"] = {
                {"code", static_cast<int>(view.lastError->code)},
                {"message", view.lastError->message}};
        } else {
            j["lastError"] = nullptr;
        }
        return j;
    }

    json failResult(const std::string& message, const RemoteView& view,
                    std::optional<int> code = std::nullopt) const {
        json out = json::object();
        out["ok"] = false;
        out["error"] = makeError(message, code);
        out["state"] = stateJson(view);
        return out;
    }

    json failResult(const std::string& message) const {
        json out = json::object();
        out["ok"] = false;
        out["error"] = makeError(message);
        return out;
    }

    // 客户端侧自动动作与重连。只在单线程 MCP 循环里调用。
    void pump() {
        const auto now = Clock::now();
        RemoteView view = session.snapshot();
        if (!wanted) return;
        if (view.phase == SessionPhase::Disconnected) {
            if (view.sessionToken.empty()) return;
            if (now < nextReconnect) return;
            std::string error;
            if (session.connect(options.host, options.port, &error)) {
                session.sendResume(view.sessionToken);
            }
            nextReconnect = now + std::chrono::seconds(2);
            return;
        }
        if (!view.room.has_value()) return;
        if (now < nextAuto) return;
        if (view.lastError.has_value()) {
            // 让调用方先看到错误，稍后再重试自动动作，避免高频刷错误。
            nextAuto = now + std::chrono::seconds(2);
            return;
        }

        const protocol::RoomState& room = *view.room;
        const bool seating = room.phase == protocol::RoomPhase::Waiting
            || room.phase == protocol::RoomPhase::Settled;
        if (!seating) return;

        const protocol::RoomSeat* own = findOwnSeat(view);
        if (own == nullptr) {
            if (!autoSeatActive) return;
            const int target = pickEmptySeat(room, options.seat);
            if (target < 0) return;
            session.dismissError();
            session.sit(target);
            nextAuto = now + std::chrono::milliseconds(300);
            return;
        }
        if (own->sittingOut) {
            if (!options.autoRebuy) return;
            session.dismissError();
            session.rebuy();
            nextAuto = now + std::chrono::milliseconds(500);
            return;
        }
        if (!own->ready) {
            if (!autoReadyActive) return;
            session.dismissError();
            session.setReady(true);
            nextAuto = now + std::chrono::milliseconds(300);
            return;
        }
        if (options.autoStart && room.phase == protocol::RoomPhase::Waiting
            && room.ownerId == view.playerId && roomCanStart(room)) {
            session.dismissError();
            session.startGame();
            nextAuto = now + std::chrono::milliseconds(1200);
        }
    }

    // 等待自动入座/准备落定；中途入房或处于非等待阶段会立即返回。
    void waitForAutoSetup() {
        const auto deadline = Clock::now() + std::chrono::seconds(3);
        while (Clock::now() < deadline) {
            pump();
            const RemoteView view = session.snapshot();
            if (view.lastError.has_value()) return;
            if (!view.room.has_value()) return;
            const protocol::RoomPhase phase = view.room->phase;
            if (phase != protocol::RoomPhase::Waiting
                && phase != protocol::RoomPhase::Settled) {
                return;
            }
            const protocol::RoomSeat* own = findOwnSeat(view);
            if (own != nullptr) {
                if (own->sittingOut && options.autoRebuy) {
                    session.waitForChange(kPollInterval);
                    continue;
                }
                if (own->ready || !autoReadyActive) return;
            } else if (!autoSeatActive) {
                return;
            }
            session.waitForChange(kPollInterval);
        }
    }

    json connect(const ConnectOptions& opts) {
        if (opts.create && !opts.roomCode.empty()) {
            return failResult("room_code and create cannot be used together");
        }
        if (opts.maxSeats < 2 || opts.maxSeats > 9) {
            return failResult("max_seats must be between 2 and 9");
        }
        if (opts.startingChips < 2) {
            return failResult("starting_chips must be at least 2");
        }
        if (opts.port == 0) {
            return failResult("port must be between 1 and 65535");
        }
        if (opts.name.empty()) {
            return failResult("name must not be empty");
        }

        if (wanted) {
            wanted = false;
            session.close();
        }
        options = opts;
        resetTracked();
        autoSeatActive = options.autoSeat;
        autoReadyActive = options.autoReady;
        nextAuto = {};
        nextReconnect = {};

        std::string error;
        if (!session.connect(options.host, options.port, &error)) {
            return failResult("connect failed: " + error);
        }
        wanted = true;
        if (!session.sendHello(options.name)) {
            wanted = false;
            session.close();
            return failResult("failed to send hello");
        }

        const auto helloDeadline = Clock::now() + kConnectTimeout;
        while (true) {
            const RemoteView view = session.snapshot();
            if (view.phase == SessionPhase::Lobby) break;
            if (view.lastError.has_value()) {
                json out = failResult(
                    "handshake failed: " + view.lastError->message, view,
                    static_cast<int>(view.lastError->code));
                session.dismissError();
                wanted = false;
                session.close();
                return out;
            }
            if (Clock::now() >= helloDeadline) {
                wanted = false;
                session.close();
                return failResult("handshake timed out");
            }
            session.waitForChange(kPollInterval);
        }

        if (options.create || !options.roomCode.empty()) {
            if (options.create) {
                protocol::RoomConfig config;
                config.mode = options.mode;
                config.maxSeats = options.maxSeats;
                config.startingChips = options.startingChips;
                config.fillWithBots = options.fillWithBots;
                if (!session.createRoom(config)) {
                    wanted = false;
                    session.close();
                    return failResult("failed to send create_room");
                }
            } else {
                if (!session.joinRoom(options.roomCode)) {
                    wanted = false;
                    session.close();
                    return failResult("failed to send join_room");
                }
            }
            const auto roomDeadline = Clock::now() + kRoomTimeout;
            while (true) {
                const RemoteView view = session.snapshot();
                if (view.lastError.has_value()) {
                    json out = failResult(
                        "room request failed: " + view.lastError->message,
                        view, static_cast<int>(view.lastError->code));
                    session.dismissError();
                    return out;
                }
                if (view.room.has_value()) {
                    observe(view);
                    break;
                }
                if (Clock::now() >= roomDeadline) {
                    return failResult(
                        "timed out waiting for room state",
                        session.snapshot());
                }
                session.waitForChange(kPollInterval);
            }

            // 等待自动入座/准备落定；短暂等待，中途入房则立即返回。
            waitForAutoSetup();
            const RemoteView settled = session.snapshot();
            if (settled.lastError.has_value()) {
                json out = failResult(
                    "connect failed: " + settled.lastError->message, settled,
                    static_cast<int>(settled.lastError->code));
                session.dismissError();
                return out;
            }
        }

        RemoteView view = session.snapshot();
        observe(view);
        json out = json::object();
        out["ok"] = true;
        out["state"] = stateJson(view);
        return out;
    }

    json disconnect() {
        wanted = false;
        session.close();
        resetTracked();
        json out = json::object();
        out["ok"] = true;
        out["state"] = stateJson(session.snapshot());
        return out;
    }

    json wait(int timeoutMs) {
        if (timeoutMs < 0) timeoutMs = 0;
        if (timeoutMs > 60000) timeoutMs = 60000;
        const auto deadline =
            Clock::now() + std::chrono::milliseconds(timeoutMs);
        observe(session.snapshot());

        while (true) {
            pump();
            const RemoteView view = session.snapshot();
            observe(view);
            if (view.lastError.has_value()) {
                json out = json::object();
                out["event"] = "error";
                out["error"] = makeError(
                    view.lastError->message,
                    static_cast<int>(view.lastError->code));
                out["state"] = stateJson(view);
                session.dismissError();
                return out;
            }
            if (view.table.has_value()
                && view.table->table.awaitingHumanAction) {
                return json{{"event", "my_turn"}, {"state", stateJson(view)}};
            }
            if (view.handResult.has_value()
                && view.handResult->handId != lastReportedResultHand) {
                lastReportedResultHand = view.handResult->handId;
                return json{{"event", "hand_result"},
                            {"state", stateJson(view)}};
            }
            if (!wanted
                || (view.phase == SessionPhase::Disconnected
                    && view.sessionToken.empty())) {
                return json{{"event", "disconnected"},
                            {"state", stateJson(view)}};
            }
            if (Clock::now() >= deadline) {
                return json{{"event", "timeout"}, {"state", stateJson(view)}};
            }
            session.waitForChange(kPollInterval);
        }
    }

    json act(const std::string& rawAction, std::optional<int> amount,
             std::optional<int> raiseTo) {
        RemoteView view = session.snapshot();
        observe(view);
        if (!wanted || !view.table.has_value()
            || !view.table->table.awaitingHumanAction) {
            return failResult("not your turn (or no hand in progress)", view);
        }

        const TableSnapshot& table = view.table->table;
        const DecisionRequest& decision = table.decision;
        std::string action = rawAction;
        std::transform(action.begin(), action.end(), action.begin(),
                       [](unsigned char ch) {
                           return static_cast<char>(std::tolower(ch));
                       });
        const int myIndex = table.humanPlayerIndex;
        const PlayerSnapshot* mine =
            (myIndex >= 0
             && myIndex < static_cast<int>(table.players.size()))
            ? &table.players[static_cast<std::size_t>(myIndex)]
            : nullptr;
        if (mine == nullptr) {
            return failResult("player seat is not present in table view", view);
        }
        const int committed = streetCommitted(table, myIndex);

        ACTION protoAction = CALL;
        int protoAmount = 0;
        if (action == "fold") {
            if (!hasLegal(decision, FOLD)) {
                return failResult("fold is not legal now", view);
            }
            protoAction = FOLD;
        } else if (action == "check") {
            if (!hasLegal(decision, CALL) || decision.chipsToCall != 0) {
                return failResult(
                    "check is not available; calling costs "
                        + std::to_string(decision.chipsToCall),
                    view);
            }
            protoAction = CALL;
        } else if (action == "call") {
            if (!hasLegal(decision, CALL)) {
                return failResult("call is not legal now", view);
            }
            protoAction = CALL;
        } else if (action == "raise" || action == "all_in"
                   || action == "allin") {
            if (!hasLegal(decision, RAISE)) {
                return failResult(
                    "raise is not legal now (no raise right or no chips)",
                    view);
            }
            if (action == "all_in" || action == "allin") {
                if (amount.has_value() || raiseTo.has_value()) {
                    return failResult(
                        "all_in does not take amount or raise_to", view);
                }
                protoAmount = decision.maxRaise;
            } else {
                if (amount.has_value() && raiseTo.has_value()) {
                    return failResult(
                        "provide only one of amount or raise_to", view);
                }
                if (raiseTo.has_value()) {
                    if (table.stateCode > 0 && !trackedFromStart) {
                        return failResult(
                            "raise_to is unavailable after joining mid-hand "
                            "postflop; use amount instead",
                            view);
                    }
                    protoAmount = *raiseTo - committed;
                } else if (amount.has_value()) {
                    protoAmount = *amount;
                } else {
                    return failResult("raise requires amount or raise_to",
                                      view);
                }
            }
            if (protoAmount < decision.minRaise
                || protoAmount > decision.maxRaise) {
                return failResult(
                    "raise amount out of range: amount must be between "
                        + std::to_string(decision.minRaise) + " and "
                        + std::to_string(decision.maxRaise)
                        + " (raise_to between "
                        + std::to_string(committed + decision.minRaise)
                        + " and "
                        + std::to_string(committed + decision.maxRaise) + ")",
                    view);
            }
            protoAction = RAISE;
        } else {
            return failResult(
                "unknown action '" + rawAction
                    + "'; use fold, call, check, raise or all_in",
                view);
        }

        const std::string beforeAck = view.lastAck.has_value()
            ? view.lastAck->requestId
            : std::string();
        const std::uint64_t beforeHand = view.table->meta.handId;
        const std::uint64_t beforeSeq = view.table->meta.tableSeq;

        session.dismissError();
        if (!session.submitAction(protoAction, protoAmount)) {
            return failResult("failed to send action",
                              session.snapshot());
        }
        const auto deadline = Clock::now() + kActTimeout;
        Clock::time_point ackAt{};
        while (Clock::now() < deadline) {
            const RemoteView current = session.snapshot();
            if (current.lastError.has_value()) {
                json out = json::object();
                out["ok"] = false;
                out["error"] = makeError(
                    current.lastError->message,
                    static_cast<int>(current.lastError->code));
                out["state"] = stateJson(current);
                session.dismissError();
                return out;
            }
            const bool tableChanged = current.table.has_value()
                && (current.table->meta.handId != beforeHand
                    || current.table->meta.tableSeq > beforeSeq);
            const bool ackChanged = current.lastAck.has_value()
                && current.lastAck->requestId != beforeAck;
            if (tableChanged) {
                observe(current);
                json out = json::object();
                out["ok"] = true;
                out["state"] = stateJson(current);
                return out;
            }
            if (ackChanged) {
                // ACK 先于广播到达；给新的 table_view 一个很短的窗口。
                if (ackAt == Clock::time_point{}) ackAt = Clock::now();
                if (Clock::now() >= ackAt + std::chrono::milliseconds(300)) {
                    observe(current);
                    json out = json::object();
                    out["ok"] = true;
                    out["state"] = stateJson(current);
                    return out;
                }
            }
            session.waitForChange(kPollInterval);
        }
        return failResult("timed out waiting for server acknowledgement",
                          session.snapshot());
    }

    json room(const std::string& rawOp, std::optional<int> seat,
              const std::string& roomCode) {
        std::string op = rawOp;
        std::transform(op.begin(), op.end(), op.begin(),
                       [](unsigned char ch) {
                           return static_cast<char>(std::tolower(ch));
                       });
        RemoteView view = session.snapshot();
        if (!wanted || view.phase == SessionPhase::Disconnected) {
            return failResult("not connected", view);
        }

        const auto sendAndWait = [&](const std::function<bool()>& send) -> json {
            session.dismissError();
            RemoteView current = session.snapshot();
            const std::uint64_t beforeGen = current.generation;
            if (!send()) {
                return failResult("failed to send request", current);
            }
            const auto deadline = Clock::now() + kRoomOpTimeout;
            while (Clock::now() < deadline) {
                current = session.snapshot();
                if (current.lastError.has_value()) {
                    json out = json::object();
                    out["ok"] = false;
                    out["error"] = makeError(
                        current.lastError->message,
                        static_cast<int>(current.lastError->code));
                    out["state"] = stateJson(current);
                    session.dismissError();
                    return out;
                }
                if (current.generation != beforeGen) {
                    // 先等广播安静下来（例如 start_game 的 room_state 后
                    // 紧跟 table_view），再返回状态。
                    auto quietDeadline =
                        Clock::now() + std::chrono::milliseconds(80);
                    const auto hardDeadline =
                        Clock::now() + std::chrono::milliseconds(600);
                    while (Clock::now() < quietDeadline
                           && Clock::now() < hardDeadline) {
                        if (session.waitForChange(
                                std::chrono::milliseconds(25))) {
                            current = session.snapshot();
                            if (current.lastError.has_value()) break;
                            quietDeadline =
                                Clock::now()
                                + std::chrono::milliseconds(50);
                        } else {
                            break;
                        }
                    }
                    current = session.snapshot();
                    if (current.lastError.has_value()) {
                        json out = json::object();
                        out["ok"] = false;
                        out["error"] = makeError(
                            current.lastError->message,
                            static_cast<int>(current.lastError->code));
                        out["state"] = stateJson(current);
                        session.dismissError();
                        return out;
                    }
                    observe(current);
                    json out = json::object();
                    out["ok"] = true;
                    out["state"] = stateJson(current);
                    return out;
                }
                session.waitForChange(kPollInterval);
            }
            return failResult("timed out waiting for server response",
                              session.snapshot());
        };

        if (op == "sit") {
            autoSeatActive = true;
            int target = seat.value_or(-1);
            if (target < 0) {
                if (!view.room.has_value()) {
                    return failResult("not in a room", view);
                }
                target = pickEmptySeat(*view.room, options.seat);
                if (target < 0) return failResult("no empty seat", view);
            }
            return sendAndWait([&] { return session.sit(target); });
        }
        if (op == "stand") {
            autoSeatActive = false;
            return sendAndWait([&] { return session.stand(); });
        }
        if (op == "ready") {
            autoReadyActive = true;
            return sendAndWait([&] { return session.setReady(true); });
        }
        if (op == "unready") {
            autoReadyActive = false;
            return sendAndWait([&] { return session.setReady(false); });
        }
        if (op == "start") {
            return sendAndWait([&] { return session.startGame(); });
        }
        if (op == "next_hand") {
            return sendAndWait([&] { return session.nextHand(); });
        }
        if (op == "rebuy") {
            return sendAndWait([&] { return session.rebuy(); });
        }
        if (op == "create_room") {
            protocol::RoomConfig config;
            config.mode = options.mode;
            config.maxSeats = options.maxSeats;
            config.startingChips = options.startingChips;
            config.fillWithBots = options.fillWithBots;
            json result =
                sendAndWait([&] { return session.createRoom(config); });
            if (result.value("ok", false)) {
                waitForAutoSetup();
                const RemoteView after = session.snapshot();
                if (after.lastError.has_value()) {
                    json out = json::object();
                    out["ok"] = false;
                    out["error"] = makeError(
                        after.lastError->message,
                        static_cast<int>(after.lastError->code));
                    out["state"] = stateJson(after);
                    session.dismissError();
                    return out;
                }
                observe(after);
                result["state"] = stateJson(after);
            }
            return result;
        }
        if (op == "join_room") {
            const std::string code =
                !roomCode.empty() ? roomCode : options.roomCode;
            if (code.empty()) {
                return failResult("join_room requires room_code", view);
            }
            json result =
                sendAndWait([&] { return session.joinRoom(code); });
            if (result.value("ok", false)) {
                waitForAutoSetup();
                const RemoteView after = session.snapshot();
                if (after.lastError.has_value()) {
                    json out = json::object();
                    out["ok"] = false;
                    out["error"] = makeError(
                        after.lastError->message,
                        static_cast<int>(after.lastError->code));
                    out["state"] = stateJson(after);
                    session.dismissError();
                    return out;
                }
                observe(after);
                result["state"] = stateJson(after);
            }
            return result;
        }
        return failResult("unknown room op '" + rawOp + "'", view);
    }
};

AgentSession::AgentSession() : impl_(std::make_unique<Impl>()) {}

AgentSession::~AgentSession() = default;

json AgentSession::connect(const ConnectOptions& options) {
    return impl_->connect(options);
}

json AgentSession::disconnect() {
    return impl_->disconnect();
}

json AgentSession::state() {
    const RemoteView view = impl_->session.snapshot();
    impl_->observe(view);
    return impl_->stateJson(view);
}

json AgentSession::wait(int timeoutMs) {
    return impl_->wait(timeoutMs);
}

json AgentSession::act(const std::string& action, std::optional<int> amount,
                       std::optional<int> raiseTo) {
    return impl_->act(action, amount, raiseTo);
}

json AgentSession::room(const std::string& op, std::optional<int> seat,
                        const std::string& roomCode) {
    return impl_->room(op, seat, roomCode);
}

} // namespace holdem::agent
