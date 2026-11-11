#include "holdem/net/framed_transport.h"
#include "holdem/net/transport.h"
#include "holdem/protocol/messages.h"

#include <cassert>
#include <optional>
#include <string>

namespace {

using namespace holdem;
using namespace holdem::protocol;

TableSnapshot makeMinimalTable() {
    TableSnapshot table;
    table.stateCode = 0;
    table.state = "preflop";
    table.pot = 3;
    table.dealerIndex = 1;
    table.activePlayerIndex = 0;
    table.humanPlayerIndex = 0;
    table.roundEnded = false;
    table.roundSettled = false;
    table.awaitingHumanAction = true;
    table.decision.playerIndex = 0;
    table.decision.human = true;
    table.decision.chipsToCall = 2;
    table.decision.minRaise = 3;
    table.decision.maxRaise = 198;
    table.decision.legalActions = {FOLD, CALL, RAISE};

    PlayerSnapshot human;
    human.index = 0;
    human.name = "Alice";
    human.position = " S B ";
    human.chips = 198;
    human.committed = 2;
    human.active = true;
    human.human = true;
    human.lastAction = actInfo();
    human.cards = {CardSnapshot{12, 2, true},
                   CardSnapshot{10, 1, true}};
    table.players.push_back(human);

    PlayerSnapshot bot;
    bot.index = 1;
    bot.name = "BP1";
    bot.position = " B B ";
    bot.chips = 198;
    bot.committed = 1;
    bot.active = false;
    bot.human = false;
    bot.lastAction = actInfo();
    bot.cards = {CardSnapshot{}, CardSnapshot{}};
    table.players.push_back(bot);

    return table;
}

} // namespace

int main() {
    auto pair = net::MemoryTransport::createPair();
    net::FramedTransport client(*pair.first);
    net::FramedTransport server(*pair.second);

    TableView view;
    view.meta = TableMeta{"ABC123", 17, 43, 9, 27150};
    view.table = makeMinimalTable();

    const Envelope envelope =
        makeMessage(message_type::tableView, view, "tv-1");
    const std::string text = serializeEnvelope(envelope);
    assert(!text.empty());
    assert(text.size() <= kMaxMessageBytes);

    assert(client.send(text));
    const std::optional<std::string> wire = server.receive();
    assert(wire.has_value());
    assert(*wire == text);

    const Envelope decoded = parseEnvelope(*wire);
    assert(decoded.id == "tv-1");
    const TableView decodedView =
        parsePayload<TableView>(decoded, message_type::tableView);
    assert(decodedView.meta.roomCode == "ABC123");
    assert(decodedView.meta.handId == 17);
    assert(decodedView.table.state == "preflop");
    assert(decodedView.table.players.size() == 2);
    assert(decodedView.table.players[0].cards[0].visible);
    assert(!decodedView.table.players[1].cards[0].visible);
    assert(decodedView.table.players[1].cards[0].rank == -1);

    // Multiple messages in order in both directions.
    {
        const Envelope hello =
            makeMessage(message_type::hello, Hello{"1.0.0", "Alice"}, "h-1");
        assert(server.send(serializeEnvelope(hello)));

        const Envelope ack = makeMessage(
            message_type::actionAck, ActionAck{"h-1", 44, 10}, "a-1");
        assert(client.send(serializeEnvelope(ack)));

        const auto serverToClient = client.receive();
        assert(serverToClient.has_value());
        const Envelope helloBack = parseEnvelope(*serverToClient);
        assert(helloBack.type == message_type::hello);
        assert(parsePayload<Hello>(helloBack, message_type::hello).nickname
               == "Alice");

        const auto clientToServer = server.receive();
        assert(clientToServer.has_value());
        const Envelope ackBack = parseEnvelope(*clientToServer);
        const ActionAck parsedAck =
            parsePayload<ActionAck>(ackBack, message_type::actionAck);
        assert(parsedAck.tableSeq == 44);
        assert(parsedAck.turnSeq == 10);
    }

    return 0;
}
