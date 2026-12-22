#include "holdem/agent/agent_session.h"
#include "holdem/version.h"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstdio>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {

using json = nlohmann::json;
using holdem::agent::AgentSession;
using holdem::agent::ConnectOptions;

constexpr const char* kDefaultProtocolVersion = "2025-06-18";

constexpr const char* kInstructions =
    "Headless poker agent bridge for Bot or Fold. Typical loop:\n"
    "1. holdem_connect with room_code to join a human's room, or create {...} "
    "to host a room. The bridge auto-seats, readies, rebuys after busting, "
    "auto-starts when owner and all humans are ready, and reconnects.\n"
    "2. Call holdem_wait to block until event=my_turn or event=hand_result "
    "(repeat on event=timeout).\n"
    "3. On my_turn, read state.hand.me.cards, state.hand.me.decision, "
    "state.hand.players, state.hand.board and state.hand.sinceLastTurn, then "
    "call holdem_act exactly once.\n"
    "4. On hand_result, read state.lastResult, then call holdem_wait again.\n"
    "Raise amounts: decision.raise.minPutIn/maxPutIn are the bounds for "
    "holdem_act 'amount' (total chips paid by this action, including the "
    "call part). raise_to is the equivalent total commitment on this street "
    "after the raise. Table indices (hand.players[].index, activeIndex, "
    "dealerIndex) are compact table indices; room.seats[].seat is the room "
    "seat index. Cards use 23456789TJQKA + c/d/h/s, hidden cards are \"??\".";

class ArgError : public std::runtime_error {
public:
    explicit ArgError(const std::string& message)
        : std::runtime_error(message) {}
};

const json* findArg(const json& args, const char* key) {
    const auto it = args.find(key);
    if (it == args.end() || it->is_null()) return nullptr;
    return &(*it);
}

std::string requireString(const json& args, const char* key) {
    const json* value = findArg(args, key);
    if (value == nullptr) {
        throw ArgError(std::string("missing required argument '") + key + "'");
    }
    if (!value->is_string()) {
        throw ArgError(std::string("argument '") + key
                       + "' must be a string");
    }
    return value->get<std::string>();
}

std::string optString(const json& args, const char* key,
                      const std::string& fallback) {
    const json* value = findArg(args, key);
    if (value == nullptr) return fallback;
    if (!value->is_string()) {
        throw ArgError(std::string("argument '") + key
                       + "' must be a string");
    }
    return value->get<std::string>();
}

std::optional<int> optInt(const json& args, const char* key) {
    const json* value = findArg(args, key);
    if (value == nullptr) return std::nullopt;
    if (!value->is_number_integer()) {
        throw ArgError(std::string("argument '") + key
                       + "' must be an integer");
    }
    const long long parsed = value->get<long long>();
    if (parsed < -2147483648LL || parsed > 2147483647LL) {
        throw ArgError(std::string("argument '") + key + "' is out of range");
    }
    return static_cast<int>(parsed);
}

int intArgInRange(const json& args, const char* key, int fallback, int min,
                  int max) {
    const std::optional<int> value = optInt(args, key);
    const int resolved = value.has_value() ? *value : fallback;
    if (resolved < min || resolved > max) {
        throw ArgError(std::string("argument '") + key + "' must be between "
                       + std::to_string(min) + " and " + std::to_string(max));
    }
    return resolved;
}

bool boolArg(const json& args, const char* key, bool fallback) {
    const json* value = findArg(args, key);
    if (value == nullptr) return fallback;
    if (!value->is_boolean()) {
        throw ArgError(std::string("argument '") + key
                       + "' must be a boolean");
    }
    return value->get<bool>();
}

ConnectOptions parseConnectOptions(const json& args) {
    ConnectOptions options;
    options.host = optString(args, "host", options.host);
    options.port = static_cast<std::uint16_t>(
        intArgInRange(args, "port", 7777, 1, 65535));
    options.name = optString(args, "name", options.name);
    options.roomCode = optString(args, "room_code", "");
    if (const json* create = findArg(args, "create")) {
        if (!create->is_object()) {
            throw ArgError("argument 'create' must be an object");
        }
        options.create = true;
        const std::string mode = optString(*create, "mode", "standard");
        if (mode == "standard") {
            options.mode = GameMode::Standard;
        } else if (mode == "short_deck") {
            options.mode = GameMode::ShortDeck;
        } else {
            throw ArgError("create.mode must be 'standard' or 'short_deck'");
        }
        options.maxSeats = intArgInRange(*create, "max_seats", 2, 2, 9);
        options.startingChips = intArgInRange(*create, "starting_chips", 200,
                                              2, 2000000000);
        options.fillWithBots = boolArg(*create, "fill_with_bots", false);
    }
    const std::optional<int> seat = optInt(args, "seat");
    if (seat.has_value()) {
        if (*seat < 0 || *seat > 8) {
            throw ArgError("argument 'seat' must be between 0 and 8");
        }
        options.seat = *seat;
    }
    options.autoSeat = boolArg(args, "auto_seat", true);
    options.autoReady = boolArg(args, "auto_ready", true);
    options.autoRebuy = boolArg(args, "auto_rebuy", true);
    options.autoStart = boolArg(args, "auto_start", true);
    return options;
}

json toolsList() {
    json tools = json::array();

    tools.push_back(json{
        {"name", "holdem_connect"},
        {"description",
         "Connect to a Bot or Fold server as a player. Join an existing room "
         "with room_code, or create a new room by passing create (object). "
         "The bridge automatically sits in an empty seat, readies up, rebuys "
         "after busting, auto-starts the game when owner and all humans are "
         "ready, and reconnects on network drops. Blocks until welcome/room "
         "setup settles, then returns ok=true and the compact state."},
        {"inputSchema",
         json{
             {"type", "object"},
             {"properties",
              json{
                  {"host", json{{"type", "string"},
                                {"description",
                                 "Server host (default 127.0.0.1)"}}},
                  {"port", json{{"type", "integer"},
                                {"description",
                                 "Server TCP port (default 7777)"}}},
                  {"name", json{{"type", "string"},
                                {"description",
                                 "Nickname shown to other players (default "
                                 "Agent)"}}},
                  {"room_code",
                   json{{"type", "string"},
                        {"description", "4-digit room code to join"}}},
                  {"create",
                   json{
                       {"type", "object"},
                       {"description",
                        "Create a new room instead of joining; leave room_code "
                        "empty."},
                       {"properties",
                        json{
                            {"mode",
                             json{{"type", "string"},
                                  {"enum",
                                   json::array({"standard", "short_deck"})},
                                  {"description",
                                   "Game mode (default standard)"}}},
                            {"max_seats",
                             json{{"type", "integer"},
                                  {"minimum", 2},
                                  {"maximum", 9},
                                  {"description",
                                   "Room capacity (default 2)"}}},
                            {"starting_chips",
                             json{{"type", "integer"},
                                  {"minimum", 2},
                                  {"description",
                                   "Starting stack per player (default 200)"}}},
                            {"fill_with_bots",
                             json{{"type", "boolean"},
                                  {"description",
                                   "Fill seats left empty when the hand starts "
                                   "with server bots"}}},
                        }},
                   }},
                  {"seat",
                   json{{"type", "integer"},
                        {"description",
                         "Preferred room seat index (0-based); omit to take the "
                         "lowest empty seat"}}},
                  {"auto_seat",
                   json{{"type", "boolean"},
                        {"description",
                         "Automatically sit in an empty seat (default true)"}}},
                  {"auto_ready",
                   json{{"type", "boolean"},
                        {"description", "Automatically ready up (default true)"}}},
                  {"auto_rebuy",
                   json{{"type", "boolean"},
                        {"description",
                         "Automatically rebuy and re-ready after busting "
                         "(default true)"}}},
                  {"auto_start",
                   json{{"type", "boolean"},
                        {"description",
                         "When owner, automatically send start_game once all "
                         "humans are ready (default true)"}}},
              }},
         }},
    });

    tools.push_back(json{
        {"name", "holdem_state"},
        {"description",
         "Return the current compact state without blocking: connection, "
         "room/seat info, hand snapshot (street, board, pot, players, your "
         "hole cards), your decision and legal actions when it is your turn, "
         "the last hand result and the last error. hand.players[].index, "
         "activeIndex and dealerIndex are compact table indices (0-based); "
         "room.seats[].seat is the room seat index. Hidden opponent cards are "
         "\"??\". For raises, decision.raise.minPutIn/maxPutIn are bounds for "
         "holdem_act 'amount' (chips paid by this action, including the call "
         "part); minRaiseTo/maxRaiseTo are the equivalent total commitment on "
         "this street after the raise."},
        {"inputSchema", json{{"type", "object"}, {"properties", json::object()}}},
    });

    tools.push_back(json{
        {"name", "holdem_wait"},
        {"description",
         "Block until event=my_turn (it is your turn), event=hand_result (a "
         "hand just settled), event=error (server error), "
         "event=disconnected, or event=timeout. Always returns the latest "
         "compact state. Call after holdem_connect and after each "
         "holdem_act; call again while the event is timeout. Prefer "
         "timeout_ms 25000-45000 to stay below MCP host call timeouts (max "
         "60000). Auto-actions (sit/ready/rebuy/auto-start/reconnect) keep "
         "running while waiting."},
        {"inputSchema",
         json{
             {"type", "object"},
             {"properties",
              json{{"timeout_ms",
                    json{{"type", "integer"},
                         {"minimum", 0},
                         {"maximum", 60000},
                         {"default", 25000},
                         {"description", "Maximum wait in milliseconds"}}}}},
         }},
    });

    tools.push_back(json{
        {"name", "holdem_act"},
        {"description",
         "Submit your poker action when state.myTurn is true. action is one "
         "of: fold, call, check (only when toCall is 0), raise, all_in. For "
         "raise pass exactly one of: amount = total chips paid into the pot "
         "by this action (includes the call part), between "
         "decision.raise.minPutIn and maxPutIn; or raise_to = your total "
         "commitment on this street after the raise, between minRaiseTo and "
         "maxRaiseTo. Returns ok=true with the refreshed state, or ok=false "
         "with an error message plus the current state so you can re-decide."},
        {"inputSchema",
         json{
             {"type", "object"},
             {"properties",
              json{
                  {"action",
                   json{{"type", "string"},
                        {"enum", json::array({"fold", "call", "check", "raise",
                                              "all_in"})},
                        {"description", "Action to take"}}},
                  {"amount",
                   json{{"type", "integer"},
                        {"description",
                         "For raise: total chips paid by this action (call + "
                         "raise increment)"}}},
                  {"raise_to",
                   json{{"type", "integer"},
                        {"description",
                         "For raise: your total chips committed on this street "
                         "after raising"}}},
              }},
             {"required", json::array({"action"})},
         }},
    });

    tools.push_back(json{
        {"name", "holdem_room"},
        {"description",
         "Room operation: sit (optional seat), stand, ready, unready, start "
         "(owner starts first hand), next_hand (owner; usually unnecessary "
         "because the server auto-starts the next hand after a short delay "
         "when everyone is ready), rebuy, create_room (uses the create config "
         "from holdem_connect), or join_room (requires room_code). Explicit "
         "stand/unready disable auto-seat/auto-ready until you sit/ready "
         "again. Returns ok=true and refreshed state, or ok=false with error."},
        {"inputSchema",
         json{
             {"type", "object"},
             {"properties",
              json{
                  {"op",
                   json{{"type", "string"},
                        {"enum",
                         json::array({"sit", "stand", "ready", "unready",
                                      "start", "next_hand", "rebuy",
                                      "create_room", "join_room"})}}},
                  {"seat",
                   json{{"type", "integer"},
                        {"description",
                         "Room seat index (0-based) for op=sit"}}},
                  {"room_code",
                   json{{"type", "string"},
                        {"description", "Room code for op=join_room"}}},
              }},
             {"required", json::array({"op"})},
         }},
    });

    tools.push_back(json{
        {"name", "holdem_disconnect"},
        {"description",
         "Close the TCP connection. The server marks you disconnected and "
         "keeps the seat/session during its reconnect grace period. Call "
         "holdem_connect to start a new session."},
        {"inputSchema", json{{"type", "object"}, {"properties", json::object()}}},
    });

    return tools;
}

void sendJson(const json& message) {
    std::cout << message.dump() << '\n' << std::flush;
}

void sendResult(const json& id, const json& result) {
    sendJson(json{{"jsonrpc", "2.0"}, {"id", id}, {"result", result}});
}

void sendError(const json& id, int code, const std::string& message) {
    sendJson(json{{"jsonrpc", "2.0"},
                  {"id", id},
                  {"error", json{{"code", code}, {"message", message}}}});
}

json toolResult(const json& payload, bool isError) {
    json result = json::object();
    result["content"] = json::array(
        {json{{"type", "text"}, {"text", payload.dump(2)}}});
    result["structuredContent"] = payload;
    result["isError"] = isError;
    return result;
}

json handleToolCall(AgentSession& session, const json& params,
                    bool* handled) {
    *handled = true;
    if (!params.contains("name") || !params["name"].is_string()) {
        throw ArgError("tools/call requires params.name");
    }
    const std::string name = params["name"].get<std::string>();
    json args = json::object();
    if (params.contains("arguments") && !params["arguments"].is_null()) {
        if (!params["arguments"].is_object()) {
            throw ArgError("tools/call arguments must be an object");
        }
        args = params["arguments"];
    }

    if (name == "holdem_connect") {
        return session.connect(parseConnectOptions(args));
    }
    if (name == "holdem_state") {
        return session.state();
    }
    if (name == "holdem_wait") {
        const int timeoutMs = intArgInRange(args, "timeout_ms", 25000, 0, 60000);
        return session.wait(timeoutMs);
    }
    if (name == "holdem_act") {
        const std::string action = requireString(args, "action");
        const std::optional<int> amount = optInt(args, "amount");
        const std::optional<int> raiseTo = optInt(args, "raise_to");
        return session.act(action, amount, raiseTo);
    }
    if (name == "holdem_room") {
        const std::string op = requireString(args, "op");
        const std::optional<int> seat = optInt(args, "seat");
        const std::string roomCode = optString(args, "room_code", "");
        return session.room(op, seat, roomCode);
    }
    if (name == "holdem_disconnect") {
        return session.disconnect();
    }
    *handled = false;
    return json::object();
}

bool payloadIsError(const json& payload) {
    if (!payload.is_object()) return false;
    if (payload.contains("ok") && payload["ok"].is_boolean()
        && !payload["ok"].get<bool>()) {
        return true;
    }
    if (payload.contains("event") && payload["event"].is_string()) {
        const std::string event = payload["event"].get<std::string>();
        return event == "error" || event == "disconnected";
    }
    return false;
}

void printUsage(const char* argv0) {
    std::cout
        << "holdem_agent " << holdem::kVersion << "\n"
        << "MCP stdio server that lets an LLM agent play Bot or Fold online.\n\n"
        << "Usage:\n"
        << "  " << argv0 << "            run the MCP server on stdin/stdout\n"
        << "  " << argv0 << " --help     show this help\n"
        << "  " << argv0 << " --version  print version\n\n"
        << "Configure it in an MCP client, for example:\n"
        << "  command: /path/to/holdem_agent\n"
        << "The server prints one JSON-RPC message per line on stdout; logs "
           "and usage errors go to stderr.\n";
}

int runServer() {
    std::ios::sync_with_stdio(false);
    AgentSession session;
    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;

        json request;
        try {
            request = json::parse(line);
        } catch (const std::exception& error) {
            sendError(nullptr, -32700,
                      std::string("parse error: ") + error.what());
            continue;
        }
        if (!request.is_object()) {
            sendError(nullptr, -32600, "invalid request: expected an object");
            continue;
        }

        const bool hasId = request.contains("id") && !request["id"].is_null();
        const json id = hasId ? request["id"] : json(nullptr);
        const std::string method =
            request.contains("method") && request["method"].is_string()
            ? request["method"].get<std::string>()
            : std::string();
        if (method.empty()) {
            if (hasId) sendError(id, -32600, "invalid request: missing method");
            continue;
        }

        json params = json::object();
        if (request.contains("params") && !request["params"].is_null()) {
            if (!request["params"].is_object()) {
                if (hasId) {
                    sendError(id, -32602, "params must be an object");
                }
                continue;
            }
            params = request["params"];
        }

        // 通知没有 id，无需响应；initialize 后的 notifications/initialized
        // 和 notifications/cancelled 等都在这里忽略。
        if (!hasId) continue;

        if (method == "initialize") {
            std::string protocolVersion = kDefaultProtocolVersion;
            if (params.contains("protocolVersion")
                && params["protocolVersion"].is_string()) {
                protocolVersion =
                    params["protocolVersion"].get<std::string>();
            }
            json result = json::object();
            result["protocolVersion"] = protocolVersion;
            result["capabilities"] = json{{"tools", json::object()}};
            result["serverInfo"] = json{
                {"name", "holdem-agent"}, {"version", holdem::kVersion}};
            result["instructions"] = kInstructions;
            sendResult(id, result);
            continue;
        }
        if (method == "ping") {
            sendResult(id, json::object());
            continue;
        }
        if (method == "tools/list") {
            sendResult(id, json{{"tools", toolsList()}});
            continue;
        }
        if (method == "tools/call") {
            try {
                bool handled = false;
                json payload = handleToolCall(session, params, &handled);
                if (!handled) {
                    sendError(id, -32602,
                              std::string("unknown tool: ")
                                  + params.value("name", std::string()));
                    continue;
                }
                sendResult(id, toolResult(payload, payloadIsError(payload)));
            } catch (const std::exception& error) {
                json payload = json::object();
                payload["ok"] = false;
                payload["error"] = json{{"message", error.what()}};
                sendResult(id, toolResult(payload, true));
            }
            continue;
        }
        sendError(id, -32601, "method not found: " + method);
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    // MCP stdio 以换行分隔 JSON，不能让 Windows 文本模式改写换行符。
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            printUsage(argv[0]);
            return 0;
        }
        if (arg == "--version") {
            std::cout << holdem::kVersion << '\n';
            return 0;
        }
        std::cerr << "unknown argument: " << arg << '\n';
        printUsage(argv[0]);
        return 2;
    }
    return runServer();
}
