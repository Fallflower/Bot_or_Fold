#include "holdem/agent/agent_session.h"
#include "holdem/server/server.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>

namespace {

using namespace holdem;
using namespace holdem::agent;
using namespace std::chrono_literals;

} // namespace

int main() {
    server::ServerOptions options;
    options.bindAddress = "127.0.0.1";
    options.port = 0;
    options.lobby.roomOptions.actionTimeout = 10s;
    options.lobby.roomOptions.nextHandDelay = 100ms;
    options.lobby.roomOptions.botActionDelay = 20ms;
    options.lobby.roomOptions.reconnectGrace = 10s;

    server::Server server(std::move(options));
    std::string startError;
    assert(server.start(&startError));
    const std::uint16_t port = server.port();
    assert(port != 0);

    AgentSession alice;
    AgentSession bob;

    ConnectOptions aliceOptions;
    aliceOptions.host = "127.0.0.1";
    aliceOptions.port = port;
    aliceOptions.name = "AgentA";
    aliceOptions.create = true;
    aliceOptions.maxSeats = 4;
    aliceOptions.startingChips = 200;
    aliceOptions.fillWithBots = true;
    const json aliceConnected = alice.connect(aliceOptions);
    assert(aliceConnected.value("ok", false));
    assert(aliceConnected["state"]["me"]["seated"].get<bool>());
    assert(aliceConnected["state"]["me"]["ready"].get<bool>());
    const std::string roomCode =
        aliceConnected["state"]["roomCode"].get<std::string>();
    assert(roomCode.size() == 4);

    ConnectOptions bobOptions;
    bobOptions.host = "127.0.0.1";
    bobOptions.port = port;
    bobOptions.name = "AgentB";
    bobOptions.roomCode = roomCode;
    const json bobConnected = bob.connect(bobOptions);
    assert(bobConnected.value("ok", false));
    assert(bobConnected["state"]["me"]["seated"].get<bool>());
    assert(bobConnected["state"]["me"]["ready"].get<bool>());

    // 没有牌局时行动必须失败且返回错误，而不是悄悄丢弃。
    const json notTurn = bob.act("call", std::nullopt, std::nullopt);
    assert(!notTurn.value("ok", true));
    assert(notTurn["state"].is_object());

    bool sawHand = false;
    bool sawRaiseTo = false;
    bool sawOutOfRange = false;
    bool sawActionLog = false;
    std::set<std::uint64_t> completedHands;
    AgentSession* clients[2] = {&alice, &bob};
    const auto deadline = std::chrono::steady_clock::now() + 15s;

    while (std::chrono::steady_clock::now() < deadline
           && completedHands.size() < 2) {
        for (AgentSession* client : clients) {
            const json waited = client->wait(60);
            const std::string event = waited.value("event", "");
            if (event == "error") {
                std::cerr << "unexpected event error: " << waited.dump(2)
                          << '\n';
                return 1;
            }
            if (event == "hand_result") {
                const json& state = waited["state"];
                assert(state["lastResult"].is_object());
                const std::uint64_t handId =
                    state["lastResult"]["handId"].get<std::uint64_t>();
                assert(!state["lastResult"]["pots"].empty());
                completedHands.insert(handId);
                continue;
            }
            if (event != "my_turn") continue;

            const json& state = waited["state"];
            const json& hand = state["hand"];
            assert(hand["actionLog"].is_array());
            assert(hand["sinceLastTurn"].is_array());
            assert(hand["actionLogComplete"].is_boolean());
            assert(hand["players"].size() == 4);
            const json& me = hand["me"];
            assert(me["cards"].size() == 2);
            const json& decision = me["decision"];
            assert(decision["legalActions"].is_array());
            const auto& legal = decision["legalActions"];
            const bool canRaise =
                std::find(legal.begin(), legal.end(), "raise") != legal.end();
            sawHand = true;
            sawActionLog = hand.contains("sinceLastTurn")
                && hand.contains("actionLog");

            if (!sawRaiseTo && canRaise) {
                const json acted = client->act(
                    "raise", std::nullopt,
                    decision["raise"]["minRaiseTo"].get<int>());
                assert(acted.value("ok", false));
                sawRaiseTo = true;
                continue;
            }
            if (!sawOutOfRange && canRaise) {
                const int tooMuch =
                    decision["raise"]["maxPutIn"].get<int>() + 1;
                const json acted = client->act("raise", tooMuch, std::nullopt);
                assert(!acted.value("ok", true));
                assert(acted["state"]["hand"]["me"]["decision"].is_object());
                sawOutOfRange = true;
            }
            if (decision["toCall"].get<int>() == 0) {
                const json acted =
                    client->act("check", std::nullopt, std::nullopt);
                assert(acted.value("ok", false));
            } else {
                const json acted =
                    client->act("call", std::nullopt, std::nullopt);
                assert(acted.value("ok", false));
            }
        }
        std::this_thread::sleep_for(10ms);
    }

    assert(sawHand);
    assert(sawRaiseTo);
    assert(sawOutOfRange);
    assert(sawActionLog);
    assert(completedHands.size() >= 2);

    const json state = alice.state();
    assert(state["connected"].get<bool>());
    const json disconnected = alice.disconnect();
    assert(disconnected.value("ok", false));
    assert(!disconnected["state"]["connected"].get<bool>());

    std::cout << "agent_session_test passed\n";
    return 0;
}
