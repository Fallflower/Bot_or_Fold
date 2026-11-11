#include "holdem/cli/online.h"

#include "assistant.h"
#include "card.h"
#include "cliMenu.h"
#include "holdem/client/remote_session.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace holdem::cli {

namespace {

using namespace std::chrono_literals;

struct OnlineOptions {
    std::string host;
    std::uint16_t port = 7777;
    std::string name = "Player";
    std::string room;
    bool create = false;
    protocol::RoomConfig config;
    bool color = true;
    bool plain = false;
};

void printUsage(const char* program) {
    std::cout
        << "Usage: " << program << " --connect HOST[:PORT] [options]\n"
        << "  --name NAME                  Player name\n"
        << "  --room CODE                  Join a room directly\n"
        << "  --create                     Create a room after connecting\n"
        << "  --seats N                    Room seats 2..9 (default 2)\n"
        << "  --mode standard|short        Game mode (default standard)\n"
        << "  --chips N                    Starting chips (default 200)\n"
        << "  --bots                       Fill empty seats with bots\n"
        << "  --no-color                   Disable ANSI card colors\n"
        << "  --plain                      Disable screen clearing\n"
        << "  --help                       Show this message\n"
        << "\nCommands: create/join/sit/stand/ready/unready/start/next,\n"
        << "          f/fold, c/call, r/raise AMOUNT, a/all-in, status, quit\n";
}

bool parseInt(const std::string& text, int minimum, int maximum,
              int& value) {
    try {
        std::size_t used = 0;
        const long long parsed = std::stoll(text, &used, 10);
        if (used != text.size() || parsed < minimum || parsed > maximum) {
            return false;
        }
        value = static_cast<int>(parsed);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool parseEndpoint(const std::string& endpoint, OnlineOptions& options,
                   std::string& error) {
    const std::size_t colon = endpoint.rfind(':');
    if (colon == std::string::npos) {
        options.host = endpoint;
    } else {
        options.host = endpoint.substr(0, colon);
        int port = 0;
        if (!parseInt(endpoint.substr(colon + 1), 1, 65535, port)) {
            error = "invalid port in --connect";
            return false;
        }
        options.port = static_cast<std::uint16_t>(port);
    }
    if (options.host.empty()) {
        error = "--connect requires a host";
        return false;
    }
    return true;
}

bool parseOnlineOptions(int argc, char** argv, OnlineOptions& options,
                        std::string& error) {
    options.config.mode = GameMode::Standard;
    options.config.maxSeats = 2;
    options.config.startingChips = 200;
    options.config.fillWithBots = false;

    bool sawConnect = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        auto next = [&](const char* name) -> std::string {
            if (i + 1 >= argc) {
                error = std::string("missing value for ") + name;
                return {};
            }
            return argv[++i];
        };

        if (argument == "--help" || argument == "-h") {
            printUsage(argv[0]);
            std::exit(0);
        }
        if (argument == "--connect") {
            const std::string value = next("--connect");
            if (!error.empty()) return false;
            if (!parseEndpoint(value, options, error)) return false;
            sawConnect = true;
        } else if (argument == "--name") {
            options.name = next("--name");
            if (!error.empty()) return false;
        } else if (argument == "--room") {
            options.room = next("--room");
            if (!error.empty()) return false;
        } else if (argument == "--create") {
            options.create = true;
        } else if (argument == "--seats") {
            int seats = 0;
            if (!parseInt(next("--seats"), 2, 9, seats)) {
                error = "invalid --seats";
                return false;
            }
            options.config.maxSeats = seats;
        } else if (argument == "--mode") {
            const std::string mode = next("--mode");
            if (mode == "standard") {
                options.config.mode = GameMode::Standard;
            } else if (mode == "short" || mode == "short_deck"
                       || mode == "shortdeck") {
                options.config.mode = GameMode::ShortDeck;
            } else {
                error = "invalid --mode";
                return false;
            }
        } else if (argument == "--chips") {
            int chips = 0;
            if (!parseInt(next("--chips"), 2, 2000000000, chips)) {
                error = "invalid --chips";
                return false;
            }
            options.config.startingChips = chips;
        } else if (argument == "--bots") {
            options.config.fillWithBots = true;
        } else if (argument == "--no-color") {
            options.color = false;
        } else if (argument == "--plain") {
            options.plain = true;
        } else {
            error = "unknown option: " + argument;
            return false;
        }
    }

    if (!sawConnect) {
        error = "--connect is required";
        return false;
    }
    if (options.create && !options.room.empty()) {
        error = "--room and --create cannot be combined";
        return false;
    }
    if (options.name.empty()) options.name = "Player";
    return true;
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return text;
}

std::string phaseName(client::SessionPhase phase) {
    switch (phase) {
    case client::SessionPhase::Disconnected: return "disconnected";
    case client::SessionPhase::Connecting: return "connecting";
    case client::SessionPhase::Lobby: return "lobby";
    case client::SessionPhase::InRoom: return "in room";
    case client::SessionPhase::InHand: return "in hand";
    case client::SessionPhase::Reconnecting: return "reconnecting";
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

std::string modeName(GameMode mode) {
    return mode == GameMode::ShortDeck ? "short_deck" : "standard";
}

std::string handRankName(HANDRANK rank) {
    switch (rank) {
    case HIGH_CARD: return "High Card";
    case ONE_PAIR: return "One Pair";
    case TWO_PAIR: return "Two Pair";
    case THREE_OF_A_KIND: return "Three of a Kind";
    case STRAIGHT: return "Straight";
    case FLUSH: return "Flush";
    case FULL_HOUSE: return "Full House";
    case FOUR_OF_A_KIND: return "Four of a Kind";
    case STRAIGHT_FLUSH: return "Straight Flush";
    }
    return "Unknown";
}

std::string cardText(const CardSnapshot& card, bool color) {
    if (!card.visible || card.rank < 0 || card.suit < 0) {
        return "[ ??]";
    }
    Card<CARDNUM> value(static_cast<CARDNUM>(card.rank),
                        static_cast<SUIT>(card.suit));
    value.show = true;
    if (color) return value.toColorString();
    std::string rank = num2str(static_cast<CARDNUM>(card.rank));
    if (rank == "T") rank = "10";
    return "[" + rank + suit2str(static_cast<SUIT>(card.suit)) + "]";
}

std::string cardsText(const std::vector<CardSnapshot>& cards, bool color) {
    std::string text;
    for (std::size_t i = 0; i < cards.size(); ++i) {
        if (i > 0) text += ' ';
        text += cardText(cards[i], color);
    }
    return text;
}

std::string lastActionText(const PlayerSnapshot& player) {
    if (!player.hasLastAction) return "";
    std::string text = action2str(player.lastAction.act);
    if (player.lastAction.act == RAISE) {
        text += " " + std::to_string(player.lastAction.betAmount);
    }
    return text;
}

const PlayerSnapshot* playerAt(const protocol::TableView& view,
                               int index) {
    if (index < 0
        || index >= static_cast<int>(view.table.players.size())) {
        return nullptr;
    }
    return &view.table.players[static_cast<std::size_t>(index)];
}

void renderRoom(const client::RemoteView& view) {
    if (!view.room.has_value()) return;
    const protocol::RoomState& room = *view.room;
    std::cout << "Room " << room.roomCode
              << "  phase=" << roomPhaseName(room.phase)
              << "  owner=" << room.ownerId
              << "  mode=" << modeName(room.config.mode)
              << "  seats=" << room.config.maxSeats
              << "  chips=" << room.config.startingChips << '\n';

    int ownSeat = -1;
    std::vector<bool> occupied(static_cast<std::size_t>(room.config.maxSeats),
                               false);
    std::cout << "Seat  Player               Ready  Connected  Bot  You\n";
    for (const protocol::RoomSeat& seat : room.seats) {
        if (seat.seat >= 0 && seat.seat < room.config.maxSeats) {
            occupied[static_cast<std::size_t>(seat.seat)] = true;
        }
        if (seat.playerId == view.playerId) ownSeat = seat.seat;
        std::ostringstream line;
        line << "  " << seat.seat << "   ";
        line << seat.name;
        std::cout << line.str();
        for (int pad = static_cast<int>(line.str().size()); pad < 23; ++pad) {
            std::cout << ' ';
        }
        std::cout << (seat.ready ? "yes  " : "no   ")
                  << "  " << (seat.connected ? "yes      " : "no       ")
                  << (seat.isBot ? "yes  " : "no   ")
                  << (seat.playerId == view.playerId ? " *" : "  ")
                  << '\n';
    }
    std::cout << "Empty seats:";
    bool anyEmpty = false;
    for (int i = 0; i < room.config.maxSeats; ++i) {
        if (!occupied[static_cast<std::size_t>(i)]) {
            std::cout << ' ' << i;
            anyEmpty = true;
        }
    }
    if (!anyEmpty) std::cout << " none";
    std::cout << '\n';
    if (ownSeat >= 0) {
        std::cout << "Your seat: " << ownSeat << '\n';
    } else {
        std::cout << "You are not seated. Use: sit N\n";
    }
}

void renderTable(const client::RemoteView& view, bool color) {
    if (!view.table.has_value()) return;
    const protocol::TableView& tableView = *view.table;
    const TableSnapshot& table = tableView.table;
    std::cout << "Hand #" << tableView.meta.handId
              << "  " << table.state
              << "  pot=" << table.pot
              << "  turnSeq=" << tableView.meta.turnSeq << '\n';
    std::cout << "Board: " << cardsText(table.publicCards, color) << '\n';
    std::cout << "Idx  Player               Pos    Chips  Committed  Status\n";
    for (const PlayerSnapshot& player : table.players) {
        std::ostringstream line;
        line << (player.active ? " *" : "  ");
        line << player.index;
        std::cout << line.str();
        for (int pad = static_cast<int>(line.str().size()); pad < 5; ++pad) {
            std::cout << ' ';
        }
        std::ostringstream name;
        name << player.name;
        std::cout << name.str();
        for (int pad = static_cast<int>(name.str().size()); pad < 21; ++pad) {
            std::cout << ' ';
        }
        std::cout << player.position << ' ' << player.chips << "  "
                  << player.committed << "  ";
        if (player.folded) std::cout << "folded";
        else if (player.allIn) std::cout << "all-in";
        std::cout << "  " << cardsText(player.cards, color);
        const std::string action = lastActionText(player);
        if (!action.empty()) std::cout << "  " << action;
        if (player.handType.has_value()) {
            std::cout << "  " << handRankName(player.handType->rank);
        }
        std::cout << '\n';
    }

    if (table.roundEnded) {
        std::cout << "Hand ended.\n";
        return;
    }
    if (table.awaitingHumanAction) {
        const DecisionRequest& decision = table.decision;
        std::cout << "Your turn:";
        bool canFold = false;
        bool canCall = false;
        bool canRaise = false;
        for (ACTION action : decision.legalActions) {
            if (action == FOLD) canFold = true;
            if (action == CALL) canCall = true;
            if (action == RAISE) canRaise = true;
        }
        if (canFold) std::cout << " (f)old";
        if (canCall) {
            std::cout << (decision.chipsToCall == 0 ? " (c)heck"
                                                    : " (c)all");
        }
        if (canRaise) std::cout << " (r)aise AMOUNT (a)ll-in";
        std::cout << '\n';
        std::cout << "to call=" << decision.chipsToCall
                  << "  min raise=" << decision.minRaise
                  << "  max=" << decision.maxRaise
                  << "  deadline=" << tableView.meta.actionDeadlineMs
                  << "ms\n";
    } else {
        const PlayerSnapshot* active =
            playerAt(tableView, table.activePlayerIndex);
        std::cout << "Waiting for "
                  << (active != nullptr ? active->name : "next action")
                  << "...\n";
    }
}

void renderHandResult(const client::RemoteView& view,
                      std::uint64_t& lastPrintedHand, bool plain) {
    if (!view.handResult.has_value()) return;
    if (plain && view.handResult->handId == lastPrintedHand) return;
    lastPrintedHand = view.handResult->handId;
    const RoundResult& result = view.handResult->result;
    std::cout << "Result hand #" << view.handResult->handId << ':';
    if (result.pots.empty()) {
        std::cout << " no pots";
    }
    for (std::size_t pi = 0; pi < result.pots.size(); ++pi) {
        const PotResult& pot = result.pots[pi];
        std::cout << "\n  " << (pi == 0 ? "Main" : "Side")
                  << " pot " << pot.amount << ':';
        for (const PlayerAward& award : pot.awards) {
            const PlayerSnapshot* player =
                view.table.has_value() ? playerAt(*view.table, award.playerIndex)
                                       : nullptr;
            std::cout << ' '
                      << (player != nullptr ? player->name
                                            : "seat " + std::to_string(award.playerIndex))
                      << " +" << award.amount;
        }
    }
    for (const PlayerAward& refund : result.refunds) {
        const PlayerSnapshot* player =
            view.table.has_value() ? playerAt(*view.table, refund.playerIndex)
                                   : nullptr;
        std::cout << "\n  refund "
                  << (player != nullptr ? player->name
                                        : "seat " + std::to_string(refund.playerIndex))
                  << " +" << refund.amount;
    }
    if (result.humanToppedUp) std::cout << "\n  you were re-bought";
    std::cout << '\n';
}

void renderCommands(const client::RemoteView& view) {
    if (view.table.has_value() && view.table->table.awaitingHumanAction) {
        std::cout << "Commands: f/fold  c/call/check  r/raise AMOUNT  "
                     "a/all-in  status  quit\n";
        return;
    }
    if (view.table.has_value() && !view.table->table.roundEnded) {
        std::cout << "Commands: status  quit\n";
        return;
    }
    if (!view.room.has_value()) {
        std::cout << "Commands: create [seats] [standard|short] [chips] [bots]  "
                     "join CODE  status  quit\n";
        return;
    }
    if (view.room->phase == protocol::RoomPhase::Settled) {
        std::cout << "Commands: sit N  stand  ready  unready  next  "
                     "create [seats] [standard|short] [chips] [bots]  "
                     "join CODE  status  quit\n";
    } else if (view.room->phase == protocol::RoomPhase::Waiting) {
        std::cout << "Commands: sit N  stand  ready  unready  start  "
                     "create [seats] [standard|short] [chips] [bots]  "
                     "join CODE  status  quit\n";
    } else {
        std::cout << "Commands: status  quit\n";
    }
}

void render(const client::RemoteView& view, bool color, bool plain,
            std::uint64_t& lastPrintedHand) {
    if (!plain) clearScreen();
    std::cout << "== Bot or Fold Online ==\n";
    std::cout << "Player: " << view.playerName << " (#" << view.playerId
              << ")  phase=" << phaseName(view.phase);
    if (!view.roomCode.empty()) std::cout << "  room=" << view.roomCode;
    std::cout << '\n';

    if (view.lastError.has_value()) {
        std::cout << "[error " << static_cast<int>(view.lastError->code)
                  << "] " << view.lastError->message << '\n';
    }
    if (view.room.has_value()) renderRoom(view);
    if (view.table.has_value()) renderTable(view, color);
    renderHandResult(view, lastPrintedHand, plain);
    renderCommands(view);
    std::cout << "> " << std::flush;
}

bool submitIfLegal(const client::RemoteView& view, ACTION action,
                   int amount) {
    if (!view.table.has_value() || !view.table->table.awaitingHumanAction) {
        return false;
    }
    const DecisionRequest& decision = view.table->table.decision;
    if (std::find(decision.legalActions.begin(), decision.legalActions.end(),
                  action)
        == decision.legalActions.end()) {
        return false;
    }
    if (action == RAISE
        && (amount < decision.minRaise || amount > decision.maxRaise)) {
        return false;
    }
    return true;
}

void printActionRejected(const char* message) {
    std::cout << message << '\n';
}

bool handleCommand(client::RemoteSession& session,
                   const client::RemoteView& view, const std::string& raw) {
    std::string line = raw;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::istringstream stream(line);
    std::string command;
    stream >> command;
    command = lower(command);
    if (command.empty()) return true;

    if (command == "quit" || command == "q" || command == "exit") {
        return false;
    }
    if (command == "status") return true;
    if (command == "help" || command == "?") {
        renderCommands(view);
        return true;
    }

    const bool inHand = view.table.has_value()
        && !view.table->table.roundEnded;
    const bool awaiting = view.table.has_value()
        && view.table->table.awaitingHumanAction;

    if (command == "f" || command == "fold" || command == "c"
        || command == "call" || command == "check" || command == "r"
        || command == "raise" || command == "a" || command == "allin"
        || command == "all-in") {
        if (!awaiting) {
            printActionRejected("It is not your turn.");
            return true;
        }
        ACTION action = CALL;
        int amount = 0;
        if (command == "f" || command == "fold") {
            action = FOLD;
        } else if (command == "c" || command == "call"
                   || command == "check") {
            action = CALL;
        } else if (command == "a" || command == "allin"
                   || command == "all-in") {
            action = RAISE;
            amount = view.table->table.decision.maxRaise;
            if (amount <= 0) {
                printActionRejected("There is no raise amount available.");
                return true;
            }
        } else {
            std::string amountText;
            if (!(stream >> amountText)) {
                printActionRejected("Usage: r/raise AMOUNT");
                return true;
            }
            action = RAISE;
            if (!parseInt(amountText, 1, 2000000000, amount)) {
                printActionRejected("Invalid raise amount.");
                return true;
            }
        }
        if (!submitIfLegal(view, action, amount)) {
            printActionRejected("That action is not legal right now.");
            return true;
        }
        if (!session.submitHumanAction({action, amount})) {
            printActionRejected("Failed to send the action.");
        }
        return true;
    }

    if (inHand) {
        printActionRejected("A hand is in progress; only actions/status/quit "
                            "are available.");
        return true;
    }

    if (command == "create") {
        protocol::RoomConfig config;
        config.mode = GameMode::Standard;
        config.maxSeats = 2;
        config.startingChips = 200;
        config.fillWithBots = false;
        std::string token;
        if (stream >> token) {
            if (!parseInt(token, 2, 9, config.maxSeats)) {
                printActionRejected("Usage: create [seats] [standard|short] [chips] [bots]");
                return true;
            }
        }
        if (stream >> token) {
            const std::string mode = lower(token);
            if (mode == "standard") {
                config.mode = GameMode::Standard;
            } else if (mode == "short" || mode == "short_deck"
                       || mode == "shortdeck") {
                config.mode = GameMode::ShortDeck;
            } else if (mode == "bots") {
                config.fillWithBots = true;
            } else if (!parseInt(token, 2, 2000000000,
                                 config.startingChips)) {
                printActionRejected("Usage: create [seats] [standard|short] [chips] [bots]");
                return true;
            }
        }
        while (stream >> token) {
            if (lower(token) == "bots") {
                config.fillWithBots = true;
            } else if (!parseInt(token, 2, 2000000000,
                                 config.startingChips)) {
                printActionRejected("Usage: create [seats] [standard|short] [chips] [bots]");
                return true;
            }
        }
        if (!session.createRoom(config)) {
            printActionRejected("Failed to send create_room.");
        }
        return true;
    }

    if (command == "join") {
        std::string code;
        if (!(stream >> code)) {
            printActionRejected("Usage: join CODE");
            return true;
        }
        if (!session.joinRoom(code)) {
            printActionRejected("Failed to send join_room.");
        }
        return true;
    }

    if (!view.room.has_value()) {
        printActionRejected("Join or create a room first.");
        return true;
    }

    if (command == "sit") {
        int seat = 0;
        std::string token;
        if (!(stream >> token) || !parseInt(token, 0, 8, seat)) {
            printActionRejected("Usage: sit N");
            return true;
        }
        if (!session.sit(seat)) {
            printActionRejected("Failed to send sit.");
        }
        return true;
    }
    if (command == "stand") {
        if (!session.stand()) printActionRejected("Failed to send stand.");
        return true;
    }
    if (command == "ready") {
        if (!session.setReady(true)) {
            printActionRejected("Failed to send ready.");
        }
        return true;
    }
    if (command == "unready") {
        if (!session.setReady(false)) {
            printActionRejected("Failed to send unready.");
        }
        return true;
    }
    if (command == "start") {
        if (!session.startGame()) {
            printActionRejected("Failed to send start_game.");
        }
        return true;
    }
    if (command == "next") {
        if (!session.nextHand()) {
            printActionRejected("Failed to send next_hand.");
        }
        return true;
    }

    std::cout << "Unknown command. Type help for a list.\n";
    return true;
}

class LineReader {
public:
    LineReader() : shared_(std::make_shared<Shared>()) {
        auto shared = shared_;
        std::thread([shared] {
            std::string line;
            while (std::getline(std::cin, line)) {
                {
                    std::lock_guard<std::mutex> lock(shared->mutex);
                    shared->lines.push_back(std::move(line));
                }
                shared->cv.notify_all();
            }
            {
                std::lock_guard<std::mutex> lock(shared->mutex);
                shared->eof = true;
            }
            shared->cv.notify_all();
        }).detach();
    }

    std::optional<std::string> pop(std::chrono::milliseconds timeout) {
        std::unique_lock<std::mutex> lock(shared_->mutex);
        if (shared_->lines.empty() && !shared_->eof) {
            shared_->cv.wait_for(lock, timeout);
        }
        if (shared_->lines.empty()) return std::nullopt;
        std::string line = std::move(shared_->lines.front());
        shared_->lines.pop_front();
        return line;
    }

    bool eof() const {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        return shared_->eof && shared_->lines.empty();
    }

private:
    struct Shared {
        std::mutex mutex;
        std::condition_variable cv;
        std::deque<std::string> lines;
        bool eof = false;
    };
    std::shared_ptr<Shared> shared_;
};

} // namespace

int runOnlineCli(int argc, char** argv) {
    OnlineOptions options;
    std::string error;
    if (!parseOnlineOptions(argc, argv, options, error)) {
        std::cerr << error << '\n';
        printUsage(argv[0]);
        return 2;
    }

    setConsoleToUTF8();
    client::RemoteSession session;
    if (!session.connect(options.host, options.port, &error)) {
        std::cerr << "connect failed: " << error << '\n';
        return 1;
    }
    if (!session.sendHello(options.name)) {
        std::cerr << "failed to send hello\n";
        session.close();
        return 1;
    }

    const auto helloDeadline = std::chrono::steady_clock::now() + 5s;
    while (std::chrono::steady_clock::now() < helloDeadline) {
        const client::RemoteView view = session.snapshot();
        if (view.phase == client::SessionPhase::Lobby) break;
        if (view.lastError.has_value()) {
            std::cerr << "handshake failed: " << view.lastError->message
                      << '\n';
            session.close();
            return 1;
        }
        session.waitForChange(50ms);
    }
    if (session.snapshot().phase != client::SessionPhase::Lobby) {
        std::cerr << "handshake timed out\n";
        session.close();
        return 1;
    }

    if (options.create) {
        if (!session.createRoom(options.config)) {
            std::cerr << "failed to send create_room\n";
            session.close();
            return 1;
        }
    } else if (!options.room.empty()) {
        if (!session.joinRoom(options.room)) {
            std::cerr << "failed to send join_room\n";
            session.close();
            return 1;
        }
    }

    LineReader input;
    std::uint64_t lastPrintedHand = 0;
    std::uint64_t lastGeneration = 0;
    bool firstRender = true;
    bool forceRender = true;
    bool quit = false;
    auto nextReconnect = std::chrono::steady_clock::now();

    while (!quit) {
        if (const auto line = input.pop(100ms)) {
            quit = !handleCommand(session, session.snapshot(), *line);
            forceRender = true;
        } else if (input.eof()) {
            std::cout << "\ninput closed.\n";
            break;
        }

        client::RemoteView view = session.snapshot();
        if (view.phase == client::SessionPhase::Disconnected
            && view.sessionToken.empty()) {
            std::cout << "connection closed.\n";
            break;
        }
        if (view.phase == client::SessionPhase::Disconnected
            && !view.sessionToken.empty()) {
            const auto now = std::chrono::steady_clock::now();
            if (now >= nextReconnect) {
                std::cout << "connection lost, reconnecting...\n";
                std::string reconnectError;
                if (session.connect(options.host, options.port,
                                    &reconnectError)) {
                    session.sendResume(view.sessionToken);
                } else {
                    std::cout << "reconnect failed: " << reconnectError
                              << '\n';
                }
                nextReconnect = now + 2s;
            }
            std::this_thread::sleep_for(20ms);
            continue;
        }

        if (firstRender || forceRender
            || view.generation != lastGeneration) {
            const bool hadError = view.lastError.has_value();
            render(view, options.color, options.plain, lastPrintedHand);
            lastGeneration = view.generation;
            firstRender = false;
            forceRender = false;
            if (hadError) session.dismissError();
        }
    }

    session.close();
    return 0;
}

} // namespace holdem::cli
