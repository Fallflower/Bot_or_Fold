#include "holdem/protocol/messages.h"

#include <cassert>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace holdem::protocol;

template<typename F>
void expectError(ErrorCode expected, F&& fn, const char* what) {
    bool caught = false;
    try {
        fn();
    } catch (const ProtocolError& error) {
        caught = true;
        assert(error.code() == expected);
    }
    if (!caught) {
        throw std::runtime_error(std::string("expected ProtocolError: ") + what);
    }
}

void assertCardEqual(const CardSnapshot& a, const CardSnapshot& b) {
    assert(a.visible == b.visible);
    assert(a.rank == b.rank);
    assert(a.suit == b.suit);
}

void assertHandTypeEqual(const std::optional<HandTypeDisplayData>& a,
                         const std::optional<HandTypeDisplayData>& b) {
    assert(a.has_value() == b.has_value());
    if (!a.has_value()) return;
    assert(a->rank == b->rank);
    assert(a->definingRanks == b->definingRanks);
    assert(a->kickerRank == b->kickerRank);
    assert(a->royalFlush == b->royalFlush);
}

void assertTableEqual(const TableSnapshot& a, const TableSnapshot& b) {
    assert(a.stateCode == b.stateCode);
    assert(a.state == b.state);
    assert(a.pot == b.pot);
    assert(a.dealerIndex == b.dealerIndex);
    assert(a.activePlayerIndex == b.activePlayerIndex);
    assert(a.humanPlayerIndex == b.humanPlayerIndex);
    assert(a.roundEnded == b.roundEnded);
    assert(a.roundSettled == b.roundSettled);
    assert(a.awaitingHumanAction == b.awaitingHumanAction);

    assert(a.decision.playerIndex == b.decision.playerIndex);
    assert(a.decision.human == b.decision.human);
    assert(a.decision.chipsToCall == b.decision.chipsToCall);
    assert(a.decision.minRaise == b.decision.minRaise);
    assert(a.decision.maxRaise == b.decision.maxRaise);
    assert(a.decision.legalActions == b.decision.legalActions);

    assert(a.publicCards.size() == b.publicCards.size());
    for (std::size_t i = 0; i < a.publicCards.size(); ++i) {
        assertCardEqual(a.publicCards[i], b.publicCards[i]);
    }

    assert(a.players.size() == b.players.size());
    for (std::size_t i = 0; i < a.players.size(); ++i) {
        const PlayerSnapshot& pa = a.players[i];
        const PlayerSnapshot& pb = b.players[i];
        assert(pa.index == pb.index);
        assert(pa.name == pb.name);
        assert(pa.position == pb.position);
        assert(pa.chips == pb.chips);
        assert(pa.committed == pb.committed);
        assert(pa.folded == pb.folded);
        assert(pa.allIn == pb.allIn);
        assert(pa.active == pb.active);
        assert(pa.human == pb.human);
        assert(pa.hasLastAction == pb.hasLastAction);
        assert(pa.lastAction.id == pb.lastAction.id);
        assert(pa.lastAction.stateCode == pb.lastAction.stateCode);
        assert(pa.lastAction.act == pb.lastAction.act);
        assert(pa.lastAction.betAmount == pb.lastAction.betAmount);
        assertHandTypeEqual(pa.handType, pb.handType);
        assert(pa.cards.size() == pb.cards.size());
        for (std::size_t c = 0; c < pa.cards.size(); ++c) {
            assertCardEqual(pa.cards[c], pb.cards[c]);
        }
    }

    assert(a.sidePots.size() == b.sidePots.size());
    for (std::size_t i = 0; i < a.sidePots.size(); ++i) {
        assert(a.sidePots[i].amount == b.sidePots[i].amount);
        assert(a.sidePots[i].eligiblePlayers
               == b.sidePots[i].eligiblePlayers);
    }
}

void assertRoundResultEqual(const RoundResult& a, const RoundResult& b) {
    assert(a.settled == b.settled);
    assert(a.humanToppedUp == b.humanToppedUp);
    assert(a.pots.size() == b.pots.size());
    for (std::size_t i = 0; i < a.pots.size(); ++i) {
        assert(a.pots[i].amount == b.pots[i].amount);
        assert(a.pots[i].eligiblePlayers == b.pots[i].eligiblePlayers);
        assert(a.pots[i].winners == b.pots[i].winners);
        assert(a.pots[i].awards.size() == b.pots[i].awards.size());
        for (std::size_t j = 0; j < a.pots[i].awards.size(); ++j) {
            assert(a.pots[i].awards[j].playerIndex
                   == b.pots[i].awards[j].playerIndex);
            assert(a.pots[i].awards[j].amount
                   == b.pots[i].awards[j].amount);
        }
    }
    assert(a.refunds.size() == b.refunds.size());
    for (std::size_t i = 0; i < a.refunds.size(); ++i) {
        assert(a.refunds[i].playerIndex == b.refunds[i].playerIndex);
        assert(a.refunds[i].amount == b.refunds[i].amount);
    }
}

TableSnapshot makeTable() {
    TableSnapshot table;
    table.stateCode = 1;
    table.state = "flop";
    table.pot = 12;
    table.dealerIndex = 0;
    table.activePlayerIndex = 1;
    table.humanPlayerIndex = 1;
    table.roundEnded = false;
    table.roundSettled = false;
    table.awaitingHumanAction = true;
    table.decision.playerIndex = 1;
    table.decision.human = true;
    table.decision.chipsToCall = 2;
    table.decision.minRaise = 3;
    table.decision.maxRaise = 198;
    table.decision.legalActions = {FOLD, CALL, RAISE};

    for (int i = 0; i < 5; ++i) {
        CardSnapshot card;
        card.visible = i < 3;
        if (card.visible) {
            card.rank = 10 + i;
            card.suit = i % 4;
        }
        table.publicCards.push_back(card);
    }

    PlayerSnapshot first;
    first.index = 0;
    first.name = "BP1";
    first.position = " B B ";
    first.chips = 188;
    first.committed = 4;
    first.folded = false;
    first.allIn = false;
    first.active = false;
    first.human = false;
    first.hasLastAction = true;
    first.lastAction = actInfo(0, 0, CALL, 2);
    first.cards = {CardSnapshot{}, CardSnapshot{}};
    table.players.push_back(first);

    PlayerSnapshot second;
    second.index = 1;
    second.name = "Alice";
    second.position = " S B ";
    second.chips = 190;
    second.committed = 2;
    second.folded = false;
    second.allIn = false;
    second.active = true;
    second.human = true;
    second.hasLastAction = true;
    second.lastAction = actInfo(1, 0, RAISE, 4);
    second.handType = HandTypeDisplayData{
        HIGH_CARD, {12}, 10, false};
    second.cards = {CardSnapshot{12, 2, true}, CardSnapshot{10, 1, true}};
    table.players.push_back(second);

    PlayerSnapshot third;
    third.index = 2;
    third.name = "BP2";
    third.position = "  D  ";
    third.chips = 196;
    third.committed = 0;
    third.folded = false;
    third.allIn = false;
    third.active = false;
    third.human = false;
    third.hasLastAction = false;
    third.lastAction = actInfo();
    third.cards = {CardSnapshot{}, CardSnapshot{}};
    table.players.push_back(third);

    table.sidePots.push_back(SidePot{12, {0, 1, 2}});
    return table;
}

TableMeta makeMeta() {
    TableMeta meta;
    meta.roomCode = "ABC123";
    meta.handId = 17;
    meta.tableSeq = 43;
    meta.turnSeq = 9;
    meta.actionDeadlineMs = 27150;
    return meta;
}

RoomState makeRoomState() {
    RoomState room;
    room.roomCode = "ABC123";
    room.ownerId = 1001;
    room.phase = RoomPhase::Waiting;
    room.seats = {
        RoomSeat{0, 1001, "Alice", true, true, false, false},
        RoomSeat{1, 1002, "Bob", false, true, false, true},
    };
    room.config = RoomConfig{GameMode::Standard, 6, 200, false};
    return room;
}

RoundResult makeRoundResult() {
    RoundResult result;
    result.settled = true;
    result.humanToppedUp = false;
    PotResult pot;
    pot.amount = 12;
    pot.eligiblePlayers = {0, 1};
    pot.winners = {1};
    pot.awards = {PlayerAward{1, 12}};
    result.pots.push_back(pot);
    result.refunds.push_back(PlayerAward{0, 2});
    return result;
}

template<typename T>
T roundTrip(const T& value, const char* type) {
    const Envelope encoded = makeMessage(type, value, "req-1");
    assert(encoded.version == kProtocolVersion);
    assert(encoded.type == type);
    assert(encoded.id == "req-1");

    const std::string text = serializeEnvelope(encoded);
    const Envelope decoded = parseEnvelope(text);
    assert(decoded.version == kProtocolVersion);
    assert(decoded.type == type);
    assert(decoded.id == "req-1");
    return parsePayload<T>(decoded, type);
}

} // namespace

int main() {
    // Envelope: empty id is omitted but round-trips.
    {
        Hello hello{"1.0.0", "Alice"};
        Envelope envelope = makeMessage(message_type::hello, hello);
        const std::string text = serializeEnvelope(envelope);
        const Envelope decoded = parseEnvelope(text);
        assert(decoded.id.empty());
        const Hello parsed = parsePayload<Hello>(decoded, message_type::hello);
        assert(parsed.clientVersion == "1.0.0");
        assert(parsed.nickname == "Alice");
    }

    // Client -> server messages.
    {
        const Hello value = roundTrip(Hello{"1.0.0", "Alice"},
                                      message_type::hello);
        assert(value.nickname == "Alice");
    }
    {
        const HelloOk value = roundTrip(
            HelloOk{42, "token-42", "1.0.0"}, message_type::helloOk);
        assert(value.playerId == 42);
        assert(value.sessionToken == "token-42");
    }
    {
        const CreateRoom value = roundTrip(
            CreateRoom{RoomConfig{GameMode::ShortDeck, 9, 500, true}},
            message_type::createRoom);
        assert(value.config.mode == GameMode::ShortDeck);
        assert(value.config.maxSeats == 9);
        assert(value.config.startingChips == 500);
        assert(value.config.fillWithBots);
    }
    {
        const JoinRoom value = roundTrip(JoinRoom{"ABC123"},
                                         message_type::joinRoom);
        assert(value.roomCode == "ABC123");
    }
    {
        const Sit value = roundTrip(Sit{8}, message_type::sit);
        assert(value.seat == 8);
    }
    {
        (void)roundTrip(Stand{}, message_type::stand);
    }
    {
        const Ready value = roundTrip(Ready{true}, message_type::ready);
        assert(value.ready);
    }
    {
        (void)roundTrip(StartGame{}, message_type::startGame);
    }
    {
        (void)roundTrip(Rebuy{}, message_type::rebuy);
    }
    {
        const PlayerAction value = roundTrip(
            PlayerAction{"ABC123", 17, 9, RAISE, 12},
            message_type::action);
        assert(value.roomCode == "ABC123");
        assert(value.handId == 17);
        assert(value.turnSeq == 9);
        assert(value.action == RAISE);
        assert(value.amount == 12);
    }
    {
        const NextHand value = roundTrip(NextHand{"ABC123"},
                                         message_type::nextHand);
        assert(value.roomCode == "ABC123");
    }
    {
        const Resume value = roundTrip(
            Resume{"token-42", 43}, message_type::resume);
        assert(value.sessionToken == "token-42");
        assert(value.lastTableSeq == 43);
    }
    {
        const Ping value = roundTrip(
            Ping{1730000000000LL}, message_type::ping);
        assert(value.clientTimeMs == 1730000000000LL);
    }

    // Server -> client messages.
    {
        const RoomState value = roundTrip(makeRoomState(),
                                          message_type::roomState);
        assert(value.roomCode == "ABC123");
        assert(value.ownerId == 1001);
        assert(value.phase == RoomPhase::Waiting);
        assert(value.seats.size() == 2);
        assert(value.seats[1].name == "Bob");
        assert(value.seats[1].sittingOut);
        assert(value.config.maxSeats == 6);
    }
    {
        TableView view;
        view.meta = makeMeta();
        view.table = makeTable();
        const TableView value = roundTrip(view, message_type::tableView);
        assert(value.meta.roomCode == "ABC123");
        assert(value.meta.handId == 17);
        assert(value.meta.tableSeq == 43);
        assert(value.meta.turnSeq == 9);
        assert(value.meta.actionDeadlineMs == 27150);
        assertTableEqual(value.table, view.table);

        // Hidden cards must never contain rank/suit in the wire format.
        const json payload = json(view.table);
        for (const json& player : payload["players"]) {
            for (const json& card : player["cards"]) {
                if (!card["visible"].get<bool>()) {
                    assert(!card.contains("rank"));
                    assert(!card.contains("suit"));
                }
            }
        }
        for (const json& card : payload["publicCards"]) {
            if (!card["visible"].get<bool>()) {
                assert(!card.contains("rank"));
                assert(!card.contains("suit"));
            }
        }
    }
    {
        const ActionAck value = roundTrip(
            ActionAck{"req-1", 44, 10}, message_type::actionAck);
        assert(value.requestId == "req-1");
        assert(value.tableSeq == 44);
        assert(value.turnSeq == 10);
    }
    {
        HandResult hand;
        hand.handId = 17;
        hand.result = makeRoundResult();
        hand.nextHandInMs = 5000;
        const HandResult value = roundTrip(hand, message_type::handResult);
        assert(value.handId == 17);
        assert(value.nextHandInMs == 5000);
        assertRoundResultEqual(value.result, hand.result);
    }
    {
        const PlayerEvent value = roundTrip(
            PlayerEvent{PlayerEventKind::Disconnected, 1002, 1},
            message_type::playerEvent);
        assert(value.event == PlayerEventKind::Disconnected);
        assert(value.playerId == 1002);
        assert(value.seat == 1);
    }
    {
        const ErrorResponse value = roundTrip(
            ErrorResponse{ErrorCode::StaleTurn, "stale turn", "req-9"},
            message_type::error);
        assert(value.code == ErrorCode::StaleTurn);
        assert(value.message == "stale turn");
        assert(value.requestId.has_value());
        assert(*value.requestId == "req-9");
    }
    {
        const ErrorResponse value = roundTrip(
            ErrorResponse{ErrorCode::Internal, "internal", std::nullopt},
            message_type::error);
        assert(!value.requestId.has_value());
    }
    {
        const Pong value = roundTrip(Pong{100, 250}, message_type::pong);
        assert(value.clientTimeMs == 100);
        assert(value.serverTimeMs == 250);
    }
    {
        Resync resync;
        resync.room = makeRoomState();
        TableView view;
        view.meta = makeMeta();
        view.table = makeTable();
        resync.table = view;
        resync.handResult = HandResult{17, makeRoundResult(), 5000};
        const Resync value = roundTrip(resync, message_type::resync);
        assert(value.room.roomCode == "ABC123");
        assert(value.table.has_value());
        assert(value.handResult.has_value());
        assert(value.handResult->handId == 17);
        assert(value.handResult->result.settled);
        assertTableEqual(value.table->table, view.table);
    }
    {
        Resync resync;
        resync.room = makeRoomState();
        const Resync value = roundTrip(resync, message_type::resync);
        assert(!value.table.has_value());
        assert(!value.handResult.has_value());
    }

    // Unknown fields are ignored, unknown message types are preserved.
    {
        json raw = json::parse(serializeEnvelope(
            makeMessage(message_type::hello, Hello{"1.0.0", "Alice"})));
        raw["payload"]["futureField"] = 123;
        raw["futureEnvelopeField"] = true;
        const Envelope decoded = parseEnvelope(raw.dump());
        const Hello hello = parsePayload<Hello>(decoded, message_type::hello);
        assert(hello.nickname == "Alice");
    }
    {
        json raw = json::parse(serializeEnvelope(
            makeMessage(message_type::hello, Hello{"1.0.0", "Alice"})));
        raw["type"] = "future_message";
        const Envelope decoded = parseEnvelope(raw.dump());
        assert(decoded.type == "future_message");
        expectError(ErrorCode::BadRequest,
                    [&] { (void)parsePayload<Hello>(
                              decoded, message_type::hello); },
                    "parsePayload with wrong type");
    }

    // Malformed envelopes.
    expectError(ErrorCode::BadRequest,
                [] { (void)parseEnvelope("{not json"); },
                "invalid JSON");
    expectError(ErrorCode::BadRequest,
                [] { (void)parseEnvelope("[]"); },
                "non-object envelope");
    expectError(ErrorCode::BadRequest,
                [] { (void)parseEnvelope(R"({"v":1,"payload":{}})"); },
                "missing type");
    expectError(ErrorCode::BadRequest,
                [] {
                    (void)parseEnvelope(
                        R"({"v":1,"type":"hello","payload":[]})");
                },
                "non-object payload");
    expectError(ErrorCode::UnsupportedVersion,
                [] {
                    (void)parseEnvelope(
                        R"({"v":2,"type":"hello","payload":{}})");
                },
                "unsupported version");
    expectError(ErrorCode::UnsupportedVersion,
                [] {
                    (void)parseEnvelope(
                        R"({"v":0,"type":"hello","payload":{}})");
                },
                "version zero");
    expectError(ErrorCode::BadRequest,
                [] {
                    (void)parseEnvelope(
                        R"({"type":"stand","payload":{}})");
                },
                "missing version");
    expectError(ErrorCode::BadRequest,
                [] {
                    (void)parseEnvelope(
                        R"({"v":1,"type":7,"payload":{}})");
                },
                "non-string type");
    expectError(ErrorCode::BadRequest,
                [] {
                    (void)parseEnvelope(
                        R"({"v":1,"type":"stand","id":7,"payload":{}})");
                },
                "non-string id");
    expectError(ErrorCode::BadRequest,
                [] { (void)makeMessage("", Stand{}); },
                "empty message type");

    // A missing payload is treated as an empty object (empty message types).
    {
        const Envelope decoded =
            parseEnvelope(R"({"v":1,"type":"stand"})");
        assert(decoded.payload.is_object());
        assert(decoded.payload.empty());
        (void)parsePayload<Stand>(decoded, message_type::stand);
    }

    // Malformed payloads.
    {
        auto decodePayload = [](const std::string& payload,
                                const char* type) {
            Envelope envelope;
            envelope.type = type;
            envelope.payload = json::parse(payload);
            return envelope;
        };

        expectError(ErrorCode::BadRequest,
                    [&] {
                        (void)parsePayload<Hello>(
                            decodePayload(R"({"clientVersion":"1"})",
                                          message_type::hello),
                            message_type::hello);
                    },
                    "missing hello nickname");
        expectError(ErrorCode::BadRequest,
                    [&] {
                        (void)parsePayload<Hello>(
                            decodePayload(
                                R"({"clientVersion":"1","nickname":7})",
                                message_type::hello),
                            message_type::hello);
                    },
                    "numeric nickname");
        expectError(ErrorCode::BadRequest,
                    [&] {
                        (void)parsePayload<Hello>(
                            decodePayload(
                                R"({"clientVersion":"1","nickname":""})",
                                message_type::hello),
                            message_type::hello);
                    },
                    "empty nickname");
        expectError(ErrorCode::BadRequest,
                    [&] {
                        (void)parsePayload<JoinRoom>(
                            decodePayload(R"({"roomCode":"abc123"})",
                                          message_type::joinRoom),
                            message_type::joinRoom);
                    },
                    "lowercase room code");
        expectError(ErrorCode::BadRequest,
                    [&] {
                        (void)parsePayload<JoinRoom>(
                            decodePayload(R"({"roomCode":"ABC12"})",
                                          message_type::joinRoom),
                            message_type::joinRoom);
                    },
                    "short room code");
        expectError(ErrorCode::BadRequest,
                    [&] {
                        (void)parsePayload<Hello>(
                            decodePayload(
                                R"({"clientVersion":"1","nickname":"A\nB"})",
                                message_type::hello),
                            message_type::hello);
                    },
                    "nickname with control character");
        expectError(ErrorCode::BadRequest,
                    [&] {
                        (void)parsePayload<Sit>(
                            decodePayload(R"({"seat":9})",
                                          message_type::sit),
                            message_type::sit);
                    },
                    "seat out of range");
        expectError(ErrorCode::BadRequest,
                    [&] {
                        (void)parsePayload<PlayerAction>(
                            decodePayload(
                                R"({"roomCode":"ABC123","handId":1,"turnSeq":2,"action":"bet","amount":3})",
                                message_type::action),
                            message_type::action);
                    },
                    "unknown action");
        expectError(ErrorCode::BadRequest,
                    [&] {
                        (void)parsePayload<PlayerAction>(
                            decodePayload(
                                R"({"roomCode":"ABC123","handId":1,"turnSeq":2,"action":"fold","amount":3})",
                                message_type::action),
                            message_type::action);
                    },
                    "fold with amount");
        expectError(ErrorCode::BadRequest,
                    [&] {
                        (void)parsePayload<PlayerAction>(
                            decodePayload(
                                R"({"roomCode":"ABC123","handId":1,"turnSeq":2,"action":"raise"})",
                                message_type::action),
                            message_type::action);
                    },
                    "missing amount");
        expectError(ErrorCode::BadRequest,
                    [&] {
                        (void)parsePayload<Sit>(
                            decodePayload(
                                R"({"seat":18446744073709551615})",
                                message_type::sit),
                            message_type::sit);
                    },
                    "unsigned overflow in int field");
        expectError(ErrorCode::BadRequest,
                    [&] {
                        (void)parsePayload<Sit>(
                            decodePayload(
                                R"({"seat":9223372036854775808})",
                                message_type::sit),
                            message_type::sit);
                    },
                    "int64 overflow in int field");
        expectError(ErrorCode::BadRequest,
                    [&] {
                        (void)parsePayload<RoomState>(
                            decodePayload(
                                R"({"roomCode":"ABC123","ownerId":1,"phase":"waiting","config":{"mode":"standard","maxSeats":2,"startingChips":200,"fillWithBots":false},"seats":[{"seat":0,"playerId":1,"name":"A","ready":true,"connected":true,"isBot":false,"sittingOut":false},{"seat":0,"playerId":2,"name":"B","ready":true,"connected":true,"isBot":false,"sittingOut":false}]})",
                                message_type::roomState),
                            message_type::roomState);
                    },
                    "duplicate seats");
        expectError(ErrorCode::BadRequest,
                    [&] {
                        (void)parsePayload<RoomState>(
                            decodePayload(
                                R"({"roomCode":"ABC123","ownerId":1,"phase":"unknown","config":{"mode":"standard","maxSeats":2,"startingChips":200,"fillWithBots":false},"seats":[]})",
                                message_type::roomState),
                            message_type::roomState);
                    },
                    "unknown phase");
        expectError(ErrorCode::BadRequest,
                    [&] {
                        (void)parsePayload<TableView>(
                            decodePayload(
                                R"({"meta":{"roomCode":"ABC123","handId":1,"tableSeq":1,"turnSeq":1,"deadlineRemainingMs":-1}})",
                                message_type::tableView),
                            message_type::tableView);
                    },
                    "negative deadline");

        // A hidden card with stale rank/suit values must be normalized.
        {
            Envelope envelope;
            envelope.type = message_type::tableView;
            json table = json(makeTable());
            table["players"][0]["cards"][0]["rank"] = 4;
            table["players"][0]["cards"][0]["suit"] = 1;
            envelope.payload = json{
                {"meta", makeMeta()},
                {"table", table},
            };
            TableView view = parsePayload<TableView>(
                envelope, message_type::tableView);
            for (const PlayerSnapshot& player : view.table.players) {
                for (const CardSnapshot& card : player.cards) {
                    if (!card.visible) {
                        assert(card.rank == -1);
                        assert(card.suit == -1);
                    }
                }
            }
        }

        // Visible cards require rank/suit.
        {
            json table = json(makeTable());
            table["players"][0]["cards"][0]["visible"] = true;
            Envelope envelope;
            envelope.type = message_type::tableView;
            envelope.payload = json{
                {"meta", makeMeta()},
                {"table", table},
            };
            expectError(ErrorCode::BadRequest,
                        [&] {
                            (void)parsePayload<TableView>(
                                envelope, message_type::tableView);
                        },
                        "visible card missing rank");
        }

        // stateCode and state text must agree.
        {
            json table = json(makeTable());
            table["stateCode"] = 2;
            Envelope envelope;
            envelope.type = message_type::tableView;
            envelope.payload = json{
                {"meta", makeMeta()},
                {"table", table},
            };
            expectError(ErrorCode::BadRequest,
                        [&] {
                            (void)parsePayload<TableView>(
                                envelope, message_type::tableView);
                        },
                        "state mismatch");
        }

        // decision.playerIndex must match activePlayerIndex.
        {
            json table = json(makeTable());
            table["decision"]["playerIndex"] = 0;
            Envelope envelope;
            envelope.type = message_type::tableView;
            envelope.payload = json{
                {"meta", makeMeta()},
                {"table", table},
            };
            expectError(ErrorCode::BadRequest,
                        [&] {
                            (void)parsePayload<TableView>(
                                envelope, message_type::tableView);
                        },
                        "decision/active mismatch");
        }

        auto parseMutatedTable = [](const json& table) {
            Envelope envelope;
            envelope.type = message_type::tableView;
            envelope.payload = json{
                {"meta", makeMeta()},
                {"table", table},
            };
            return parsePayload<TableView>(
                envelope, message_type::tableView);
        };

        {
            json table = json(makeTable());
            table["players"][0]["human"] = true;
            expectError(ErrorCode::BadRequest,
                        [&] { (void)parseMutatedTable(table); },
                        "human flag mismatch");
        }
        {
            json table = json(makeTable());
            table["players"][0]["active"] = true;
            expectError(ErrorCode::BadRequest,
                        [&] { (void)parseMutatedTable(table); },
                        "multiple active players");
        }
        {
            json table = json(makeTable());
            table["players"][0]["hasLastAction"] = false;
            expectError(ErrorCode::BadRequest,
                        [&] { (void)parseMutatedTable(table); },
                        "hasLastAction mismatch");
        }
        {
            json table = json(makeTable());
            table["players"][1]["handType"]["rank"] = 9;
            expectError(ErrorCode::BadRequest,
                        [&] { (void)parseMutatedTable(table); },
                        "hand type rank out of range");
        }
        {
            json table = json(makeTable());
            table["decision"]["minRaise"] = 500;
            expectError(ErrorCode::BadRequest,
                        [&] { (void)parseMutatedTable(table); },
                        "minRaise greater than maxRaise");
        }
        {
            json table = json(makeTable());
            table["players"][1]["cards"][0]["suit"] = 4;
            expectError(ErrorCode::BadRequest,
                        [&] { (void)parseMutatedTable(table); },
                        "suit out of range");
        }
        {
            json table = json(makeTable());
            table["stateCode"] = 4;
            table["state"] = "end";
            table["roundEnded"] = false;
            table["players"][1]["active"] = false;
            expectError(ErrorCode::BadRequest,
                        [&] { (void)parseMutatedTable(table); },
                        "roundEnded mismatch");
        }
        {
            json table = json(makeTable());
            table["roundEnded"] = true;
            table["activePlayerIndex"] = -1;
            table["awaitingHumanAction"] = false;
            table["decision"] = json{
                {"playerIndex", -1},
                {"human", false},
                {"chipsToCall", 0},
                {"minRaise", 0},
                {"maxRaise", 0},
                {"legalActions", json::array()},
            };
            expectError(ErrorCode::BadRequest,
                        [&] { (void)parseMutatedTable(table); },
                        "roundEnded with stateCode 1");
        }
        {
            json room = json(makeRoomState());
            room["config"]["maxSeats"] = 2;
            room["seats"] = json::array({
                json{{"seat", 5}, {"playerId", 1}, {"name", "A"},
                     {"ready", true}, {"connected", true},
                     {"isBot", false}},
            });
            Envelope envelope;
            envelope.type = message_type::roomState;
            envelope.payload = room;
            expectError(ErrorCode::BadRequest,
                        [&] {
                            (void)parsePayload<RoomState>(
                                envelope, message_type::roomState);
                        },
                        "seat beyond maxSeats");
        }
        {
            Envelope envelope;
            envelope.type = message_type::error;
            envelope.payload = json{
                {"code", 1000},
                {"message", ""},
            };
            expectError(ErrorCode::BadRequest,
                        [&] {
                            (void)parsePayload<ErrorResponse>(
                                envelope, message_type::error);
                        },
                        "empty error message");
        }
    }

    // Error codes outside the protocol range are rejected.
    expectError(ErrorCode::BadRequest,
                [] {
                    Envelope envelope;
                    envelope.type = message_type::error;
                    envelope.payload = json{
                        {"code", 999},
                        {"message", "bad"},
                    };
                    (void)parsePayload<ErrorResponse>(
                        envelope, message_type::error);
                },
                "unknown error code");

    // Oversized messages.
    {
        std::string huge(kMaxMessageBytes + 1, 'x');
        expectError(ErrorCode::BadRequest,
                    [&] { (void)parseEnvelope(huge); },
                    "oversized inbound message");
    }
    {
        Hello huge;
        huge.clientVersion = "1.0.0";
        huge.nickname = std::string(kMaxMessageBytes + 1, 'n');
        const Envelope envelope =
            makeMessage(message_type::hello, huge, "huge");
        expectError(ErrorCode::Internal,
                    [&] { (void)serializeEnvelope(envelope); },
                    "oversized outbound message");
    }

    // Outbound envelopes must be structurally valid too.
    expectError(ErrorCode::Internal,
                [] {
                    Envelope envelope;
                    (void)serializeEnvelope(envelope);
                },
                "outbound envelope without type");
    expectError(ErrorCode::Internal,
                [] {
                    Envelope envelope;
                    envelope.type = "hello";
                    envelope.version = 2;
                    (void)serializeEnvelope(envelope);
                },
                "outbound unsupported version");
    expectError(ErrorCode::Internal,
                [] {
                    Envelope envelope;
                    envelope.type = "hello";
                    envelope.payload = json::array();
                    (void)serializeEnvelope(envelope);
                },
                "outbound non-object payload");
    expectError(ErrorCode::Internal,
                [] {
                    Envelope envelope;
                    envelope.type = "hello";
                    envelope.id = std::string(65, 'x');
                    (void)serializeEnvelope(envelope);
                },
                "outbound oversized id");

    // Deterministic malformed-JSON fuzz: parseEnvelope must either succeed or
    // raise ProtocolError; any other exception is a failure.
    {
        std::mt19937 rng(0xC0DEC0DE);
        std::uniform_int_distribution<int> sizeDist(0, 200);
        std::uniform_int_distribution<int> byteDist(0, 255);
        int accepted = 0;
        int rejected = 0;
        for (int iteration = 0; iteration < 10000; ++iteration) {
            std::string text;
            text.resize(static_cast<std::size_t>(sizeDist(rng)));
            for (char& byte : text) {
                byte = static_cast<char>(byteDist(rng));
            }
            try {
                (void)parseEnvelope(text);
                ++accepted;
            } catch (const ProtocolError&) {
                ++rejected;
            }
        }
        assert(accepted + rejected == 10000);
        assert(rejected > 0);
    }

    return 0;
}
