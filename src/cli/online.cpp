#include "holdem/cli/online.h"

#include "assistant.h"
#include "card.h"
#include "cliMenu.h"
#include "holdem/client/remote_session.h"
#include "tableText.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <poll.h>
#include <unistd.h>
#endif

namespace holdem::cli {

namespace {

using namespace std::chrono_literals;

constexpr int kMenuRefresh = -2;
constexpr int kMenuQuit = -3;
constexpr int kMenuSent = -4;

struct OnlineOptions {
    std::string host;
    std::uint16_t port = 7777;
    std::string name = "Player";
    std::string room;
    bool create = false;
    bool configSpecified = false;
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
        << "  --help                       Show this message\n";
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
            options.configSpecified = true;
        } else if (argument == "--mode") {
            const std::string mode = next("--mode");
            if (mode == "standard") {
                options.config.mode = GameMode::Standard;
                options.configSpecified = true;
            } else if (mode == "short" || mode == "short_deck"
                       || mode == "shortdeck") {
                options.config.mode = GameMode::ShortDeck;
                options.configSpecified = true;
            } else {
                error = "invalid --mode";
                return false;
            }
        } else if (argument == "--chips") {
            int chips = 0;
            if (!parseInt(next("--chips"), 2, 100000000, chips)) {
                error = "invalid --chips";
                return false;
            }
            options.config.startingChips = chips;
            options.configSpecified = true;
        } else if (argument == "--bots") {
            options.config.fillWithBots = true;
            options.configSpecified = true;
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

std::string stripAnsi(const std::string& text) {
    std::string result;
    result.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\x1b' && i + 1 < text.size()
            && text[i + 1] == '[') {
            i += 2;
            while (i < text.size()
                   && !(text[i] >= '@' && text[i] <= '~')) {
                ++i;
            }
            continue;
        }
        result.push_back(text[i]);
    }
    return result;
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
    const auto ownerSeat = std::find_if(
        room.seats.begin(), room.seats.end(),
        [&](const protocol::RoomSeat& seat) {
            return seat.playerId == room.ownerId;
        });
    const std::string ownerName =
        ownerSeat != room.seats.end() ? ownerSeat->name
                                      : "#" + std::to_string(room.ownerId);

    std::cout << "================================================================\n";
    std::cout << "  Room:   " << room.roomCode
              << "    Phase: " << roomPhaseName(room.phase) << "\n";
    std::cout << "  Owner:  " << ownerName
              << "    Mode: " << modeName(room.config.mode)
              << "    Seats: " << room.config.maxSeats
              << "    Chips: " << room.config.startingChips << "\n";
    std::cout << "----------------------------------------------------------------\n";
    std::cout << "  Seat  Player               Ready  Conn  Bot\n";
    std::vector<bool> occupied(static_cast<std::size_t>(room.config.maxSeats),
                               false);
    for (const protocol::RoomSeat& seat : room.seats) {
        if (seat.seat >= 0 && seat.seat < room.config.maxSeats) {
            occupied[static_cast<std::size_t>(seat.seat)] = true;
        }
        std::cout << "  " << std::right << std::setw(4) << seat.seat << "  "
                  << std::left << std::setw(21) << seat.name
                  << (seat.sittingOut ? "out   "
                                      : (seat.ready ? "yes   " : "no    "))
                  << (seat.connected ? "yes   " : "no    ")
                  << (seat.isBot ? "bot" : "-  ")
                  << (seat.playerId == view.playerId ? "  *You" : "")
                  << '\n';
    }
    std::cout << "  Empty seats:";
    bool anyEmpty = false;
    for (int i = 0; i < room.config.maxSeats; ++i) {
        if (!occupied[static_cast<std::size_t>(i)]) {
            std::cout << ' ' << i;
            anyEmpty = true;
        }
    }
    if (!anyEmpty) std::cout << " none";
    const auto own = std::find_if(
        room.seats.begin(), room.seats.end(),
        [&](const protocol::RoomSeat& seat) {
            return seat.playerId == view.playerId;
        });
    if (own != room.seats.end()) {
        std::cout << "    Your seat: " << own->seat;
    } else {
        std::cout << "    You are not seated";
    }
    std::cout << "\n================================================================\n";
}

void renderHandResult(const client::RemoteView& view,
                      std::uint64_t& lastPrintedHand, bool plain) {
    if (!view.handResult.has_value()) return;
    if (plain && view.handResult->handId == lastPrintedHand) return;
    lastPrintedHand = view.handResult->handId;
    const RoundResult& result = view.handResult->result;

    std::cout << "----------------------------------------------------------------\n";
    std::cout << "  Result hand #" << view.handResult->handId << ':';
    if (result.pots.empty()) std::cout << " no pots";
    for (std::size_t pi = 0; pi < result.pots.size(); ++pi) {
        const PotResult& pot = result.pots[pi];
        std::cout << "\n    " << (pi == 0 ? "Main" : "Side")
                  << " pot " << pot.amount << ':';
        for (const PlayerAward& award : pot.awards) {
            const PlayerSnapshot* player =
                view.table.has_value()
                ? playerAt(*view.table, award.playerIndex)
                : nullptr;
            std::cout << ' '
                      << (player != nullptr
                              ? player->name
                              : "seat " + std::to_string(award.playerIndex))
                      << " +" << award.amount;
        }
    }
    for (const PlayerAward& refund : result.refunds) {
        const PlayerSnapshot* player =
            view.table.has_value()
            ? playerAt(*view.table, refund.playerIndex)
            : nullptr;
        std::cout << "\n    refund "
                  << (player != nullptr
                          ? player->name
                          : "seat " + std::to_string(refund.playerIndex))
                  << " +" << refund.amount;
    }
    if (result.humanToppedUp) std::cout << "\n    you were re-bought";
    std::cout << '\n';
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
    if (view.table.has_value()) {
        std::ostringstream table;
        holdem::printTableSnapshot(table, view.table->table);
        std::cout << (color ? table.str() : stripAnsi(table.str()));
        if (view.table->table.awaitingHumanAction) {
            const DecisionRequest& decision =
                view.table->table.decision;
            std::cout << "Turn: to call=" << decision.chipsToCall
                      << "  min raise=" << decision.minRaise
                      << "  max=" << decision.maxRaise
                      << "  deadline="
                      << view.table->meta.actionDeadlineMs << "ms\n";
        }
    }
    renderHandResult(view, lastPrintedHand, plain);
}

void waitForTableUpdate(client::RemoteSession& session,
                        std::uint64_t handId, std::uint64_t tableSeq) {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (std::chrono::steady_clock::now() < deadline) {
        const client::RemoteView view = session.snapshot();
        if (view.phase == client::SessionPhase::Disconnected
            || view.lastError.has_value() || !view.table.has_value()
            || view.table->meta.handId != handId
            || view.table->meta.tableSeq != tableSeq
            || !view.table->table.awaitingHumanAction) {
            return;
        }
        session.waitForChange(100ms);
    }
}

// 菜单等待期间关闭 canonical/echo，使单键无需回车即可被 poll 看到。
class RawTerminal {
public:
    RawTerminal() {
#if !defined(_WIN32)
        if (tcgetattr(STDIN_FILENO, &saved_) == 0) {
            termios raw = saved_;
            raw.c_lflag &= ~(ICANON | ECHO | ISIG);
            raw.c_cc[VMIN] = 1;
            raw.c_cc[VTIME] = 0;
            if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0) {
                active_ = true;
            }
        }
#endif
    }

    ~RawTerminal() {
#if !defined(_WIN32)
        if (active_) {
            tcsetattr(STDIN_FILENO, TCSANOW, &saved_);
        }
#endif
    }

    RawTerminal(const RawTerminal&) = delete;
    RawTerminal& operator=(const RawTerminal&) = delete;

private:
#if !defined(_WIN32)
    termios saved_{};
    bool active_ = false;
#endif
};

bool keyAvailable() {
#if defined(_WIN32)
    return _kbhit() != 0;
#else
    pollfd descriptor{STDIN_FILENO, POLLIN, 0};
    return ::poll(&descriptor, 1, 0) > 0;
#endif
}

int readKey() {
#if defined(_WIN32)
    return _getch();
#else
    unsigned char key = 0;
    const ssize_t received = ::read(STDIN_FILENO, &key, 1);
    return received == 1 ? static_cast<int>(key) : -1;
#endif
}

struct MenuEntry {
    char key = 0;
    std::string label;
};

void printMenuEntries(const std::vector<MenuEntry>& entries,
                      bool includePrompt, bool choicePrompt = false,
                      const char* quitLabel = "QUIT",
                      const char* quitKeyText = "[q]") {
    std::size_t labelWidth = std::string(quitLabel).size();
    for (const MenuEntry& entry : entries) {
        labelWidth = std::max(labelWidth, entry.label.size());
    }
    labelWidth += 2;
    constexpr std::size_t keyWidth = 5;  // 容纳 [1] 与 [Esc]
    const std::size_t borderWidth = 4 + labelWidth + keyWidth + 4;
    const std::string border(borderWidth, '=');

    const auto row = [&](const std::string& label,
                         const std::string& keyText) {
        std::cout << "=== " << std::left
                  << std::setw(static_cast<int>(labelWidth)) << label
                  << std::right << std::setw(static_cast<int>(keyWidth))
                  << keyText << " ===\n";
    };

    std::cout << border << '\n';
    for (const MenuEntry& entry : entries) {
        row(entry.label, std::string("[") + entry.key + "]");
    }
    row(quitLabel, quitKeyText);
    std::cout << border << '\n';
    if (includePrompt) {
        if (choicePrompt) {
            std::cout << "Please Choose: {";
            for (const MenuEntry& entry : entries) {
                std::cout << entry.key << ' ';
            }
            std::cout << "q [Esc]}: " << std::flush;
        } else {
            std::cout << "Please Choose [";
            for (std::size_t i = 0; i < entries.size(); ++i) {
                if (i > 0) std::cout << ' ';
                std::cout << entries[i].key;
            }
            std::cout << " q/Esc]: " << std::flush;
        }
    }
}

bool confirmQuit() {
    RawTerminal raw;
    std::cout << "\nQuit? [y/N]: " << std::flush;
    for (;;) {
        if (!keyAvailable()) {
            std::this_thread::sleep_for(20ms);
            continue;
        }
        const int key = readKey();
        if (key < 0) return true;  // 终端已关闭
        const int lowered = std::tolower(key);
        if (lowered == 'y') {
            std::cout << "y\n";
            return true;
        }
        if (lowered == 'n' || key == 27 || key == '\n' || key == '\r') {
            std::cout << "n\n";
            return false;
        }
    }
}

void printActionTimer(int remainingMs) {
    std::ostringstream value;
    value << std::fixed << std::setprecision(1)
          << (static_cast<double>(remainingMs) / 1000.0) << 's';
    std::cout << "\rTime left: " << std::left << std::setw(6)
              << value.str() << std::flush;
}

int waitMenu(const std::vector<MenuEntry>& entries,
             client::RemoteSession& session,
             std::uint64_t renderedGeneration,
             bool choicePrompt = false,
             bool showTimer = false) {
    // 渲染后到进入等待之间可能已经有新消息；先比较版本号，避免漏掉更新。
    if (session.generation() != renderedGeneration) return kMenuRefresh;
    printMenuEntries(entries, true, choicePrompt);
    if (showTimer) {
        std::cout << '\n';
        printActionTimer(session.remainingActionMs());
    }
    const auto finishTimer = [&] {
        if (showTimer) std::cout << '\n';
    };
    RawTerminal raw;
    for (;;) {
        if (session.generation() != renderedGeneration) {
            finishTimer();
            return kMenuRefresh;
        }
        if (showTimer) printActionTimer(session.remainingActionMs());
        if (keyAvailable()) {
            int key = readKey();
            if (key < 0) {
                finishTimer();
                return kMenuQuit;
            }
            const int lowered = std::tolower(key);
            if (key == 3 || key == 27 || lowered == 'q') {
                finishTimer();
                if (confirmQuit()) return kMenuQuit;
                return kMenuRefresh;
            }
            for (const MenuEntry& entry : entries) {
                if (lowered == entry.key) {
                    finishTimer();
                    return entry.key;
                }
            }
        }
        if (session.waitForChange(100ms)
            && session.generation() != renderedGeneration) {
            finishTimer();
            return kMenuRefresh;
        }
    }
}

bool readLine(const std::string& prompt, std::string& value) {
    std::cout << prompt << std::flush;
    if (!std::getline(std::cin, value)) return false;
    if (!value.empty() && value.back() == '\r') value.pop_back();
    return true;
}

int choiceSubmenu(const std::vector<MenuEntry>& entries,
                  const char* options) {
    printMenuEntries(entries, false, false, "Back", "[Esc]");
    return Choice("Please Choose: ", options);
}

void createRoomFlow(client::RemoteSession& session) {
    std::string line;

    // 与 GUI 一致：先收集创建房间的参数，最后才创建房间；
    // 入座是创建成功之后的独立步骤。
    const int modeChoice = choiceSubmenu(
        {{'1', "Standard"}, {'2', "Short Deck"}}, "12\x1b");
    if (modeChoice == 27 || std::tolower(modeChoice) == 'q') return;
    const GameMode mode = modeChoice == '2' ? GameMode::ShortDeck
                                            : GameMode::Standard;

    int chips = 200;
    if (!readLine("Starting chips (default 200): ", line)) return;
    if (!line.empty() && !parseInt(line, 2, 100000000, chips)) {
        std::cout << "Invalid chip amount.\n";
        return;
    }

    const int botsChoice = choiceSubmenu(
        {{'1', "No bots"}, {'2', "Fill with bots"}}, "12\x1b");
    if (botsChoice == 27 || std::tolower(botsChoice) == 'q') return;

    int capacity = 2;
    if (!readLine("Room capacity (2-9, default 2): ", line)) return;
    if (!line.empty() && !parseInt(line, 2, 9, capacity)) {
        std::cout << "Invalid room capacity.\n";
        return;
    }

    protocol::RoomConfig config;
    config.mode = mode;
    config.maxSeats = capacity;
    config.startingChips = chips;
    config.fillWithBots = botsChoice == '2';
    if (!session.createRoom(config)) {
        std::cout << "Failed to send create_room.\n";
    }
}

void joinRoomFlow(client::RemoteSession& session) {
    std::string code;
    if (!readLine("Room code: ", code)) return;
    if (code.empty()) return;
    if (!session.joinRoom(code)) {
        std::cout << "Failed to send join_room.\n";
    }
}

void sitFlow(client::RemoteSession& session, const client::RemoteView& view) {
    const int maxSeats = view.room.has_value()
        ? view.room->config.maxSeats
        : 9;
    std::string line;
    if (!readLine("Seat (0-" + std::to_string(maxSeats - 1) + "): ", line)) {
        return;
    }
    int seat = 0;
    if (!parseInt(line, 0, maxSeats - 1, seat)) {
        std::cout << "Invalid seat.\n";
        return;
    }
    if (!session.sit(seat)) {
        std::cout << "Failed to send sit.\n";
    }
}

int runActionMenu(client::RemoteSession& session,
                  const client::RemoteView& view) {
    const TableSnapshot& table = view.table->table;
    const DecisionRequest& decision = table.decision;

    struct ChoiceItem {
        char key;
        std::string label;
        int action;  // 0 fold, 1 call, 2 raise, 3 all-in
    };
    std::vector<ChoiceItem> items;
    char nextKey = '1';
    const auto hasAction = [&](ACTION action) {
        return std::find(decision.legalActions.begin(),
                         decision.legalActions.end(), action)
            != decision.legalActions.end();
    };
    if (hasAction(FOLD)) {
        items.push_back({nextKey++, "Fold", 0});
    }
    if (hasAction(CALL)) {
        items.push_back(
            {nextKey++,
             decision.chipsToCall == 0
                 ? "Check"
                 : "Call " + std::to_string(decision.chipsToCall),
             1});
    }
    if (hasAction(RAISE)) {
        items.push_back({nextKey++, "Raise", 2});
        if (decision.maxRaise > 0) {
            items.push_back(
                {nextKey++, "All-in " + std::to_string(decision.maxRaise),
                 3});
        }
    }

    std::vector<MenuEntry> menu;
    for (const ChoiceItem& item : items) {
        menu.push_back({item.key, item.label});
    }

    // 使用可刷新的菜单循环而不是阻塞 Choice：等待行动期间到达的超时、
    // 断线或房间消息都能立即触发重绘。
    const int key = waitMenu(menu, session, view.generation, true, true);
    if (key == kMenuQuit) return kMenuQuit;
    if (key == kMenuRefresh) return kMenuRefresh;

    const ChoiceItem* selected = nullptr;
    for (const ChoiceItem& item : items) {
        if (item.key == key) selected = &item;
    }
    if (selected == nullptr) return kMenuRefresh;

    ACTION action = CALL;
    int amount = 0;
    switch (selected->action) {
    case 0: action = FOLD; break;
    case 1: action = CALL; break;
    case 2: {
        action = RAISE;
        std::string amountText;
        if (!readLine("Bet Amount (min " + std::to_string(decision.minRaise)
                          + ", max " + std::to_string(decision.maxRaise)
                          + "): ",
                      amountText)
            || !parseInt(amountText, 1, 2000000000, amount)
            || amount < decision.minRaise
            || amount > decision.maxRaise) {
            std::cout << "Invalid amount.\n";
            return kMenuRefresh;
        }
        break;
    }
    case 3:
        action = RAISE;
        amount = decision.maxRaise;
        break;
    }

    if (!session.submitHumanAction({action, amount})) {
        std::cout << "Failed to send the action.\n";
        return kMenuRefresh;
    }
    return kMenuSent;
}

enum class UiAction {
    Sit,
    Stand,
    Ready,
    Unready,
    Start,
    Next,
    Rebuy,
    Status,
    CreateRoom,
    JoinRoom
};

struct UiEntry {
    char key;
    UiAction action;
    std::string label;
};

std::vector<UiEntry> buildMenu(const client::RemoteView& view) {
    std::vector<UiEntry> entries;
    char next = '1';
    if (!view.room.has_value()) {
        entries.push_back({next++, UiAction::CreateRoom, "Create room"});
        entries.push_back({next++, UiAction::JoinRoom, "Join room"});
        entries.push_back({next++, UiAction::Status, "Status"});
        return entries;
    }

    const protocol::RoomState& room = *view.room;
    const auto own = std::find_if(
        room.seats.begin(), room.seats.end(),
        [&](const protocol::RoomSeat& seat) {
            return seat.playerId == view.playerId;
        });
    const bool seated = own != room.seats.end();
    const bool ready = seated && own->ready;
    const bool waitingPhase =
        room.phase == protocol::RoomPhase::Waiting
        || room.phase == protocol::RoomPhase::Settled;

    if (waitingPhase) {
        if (!seated) {
            entries.push_back({next++, UiAction::Sit, "Sit down"});
        } else if (own->sittingOut) {
            entries.push_back({next++, UiAction::Sit, "Change seat"});
            entries.push_back({next++, UiAction::Stand, "Stand"});
            entries.push_back({next++, UiAction::Rebuy, "Re-buy"});
        } else if (!ready) {
            entries.push_back({next++, UiAction::Sit, "Change seat"});
            entries.push_back({next++, UiAction::Stand, "Stand"});
            entries.push_back({next++, UiAction::Ready, "Ready"});
        } else {
            entries.push_back({next++, UiAction::Unready, "Unready"});
        }
        if (room.ownerId == view.playerId) {
            if (room.phase == protocol::RoomPhase::Waiting) {
                entries.push_back({next++, UiAction::Start, "Start game"});
            } else if (room.phase == protocol::RoomPhase::Settled) {
                entries.push_back({next++, UiAction::Next, "Next hand"});
            }
        }
    }
    entries.push_back({next++, UiAction::Status, "Status"});
    return entries;
}

void executeMenuAction(UiAction action, client::RemoteSession& session,
                       const client::RemoteView& view) {
    switch (action) {
    case UiAction::Sit:
        sitFlow(session, view);
        break;
    case UiAction::Stand:
        if (!session.stand()) std::cout << "Failed to send stand.\n";
        break;
    case UiAction::Ready:
        if (!session.setReady(true)) {
            std::cout << "Failed to send ready.\n";
        }
        break;
    case UiAction::Unready:
        if (!session.setReady(false)) {
            std::cout << "Failed to send unready.\n";
        }
        break;
    case UiAction::Start:
        if (!session.startGame()) {
            std::cout << "Failed to send start_game.\n";
        }
        break;
    case UiAction::Next:
        if (!session.nextHand()) {
            std::cout << "Failed to send next_hand.\n";
        }
        break;
    case UiAction::Rebuy:
        if (!session.rebuy()) {
            std::cout << "Failed to send rebuy.\n";
        }
        break;
    case UiAction::Status:
        break;
    case UiAction::CreateRoom:
        createRoomFlow(session);
        break;
    case UiAction::JoinRoom:
        joinRoomFlow(session);
        break;
    }
}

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
        if (options.configSpecified) {
            if (!session.createRoom(options.config)) {
                std::cerr << "failed to send create_room\n";
                session.close();
                return 1;
            }
        } else {
            // 与 GUI 一致：先确定房间参数，再由房主真正创建，最后才落座。
            createRoomFlow(session);
        }
    } else if (!options.room.empty()) {
        if (!session.joinRoom(options.room)) {
            std::cerr << "failed to send join_room\n";
            session.close();
            return 1;
        }
    }

    std::uint64_t lastPrintedHand = 0;
    std::uint64_t lastGeneration = 0;
    bool firstRender = true;
    bool forceRender = true;
    bool quit = false;
    bool reconnectNotice = false;
    auto nextReconnect = std::chrono::steady_clock::now();

    while (!quit) {
        client::RemoteView view = session.snapshot();
        if (view.phase == client::SessionPhase::Disconnected) {
            if (view.sessionToken.empty()) {
                std::cout << "connection closed.\n";
                break;
            }
            if (!reconnectNotice) {
                std::cout << "connection lost, reconnecting...\n";
                reconnectNotice = true;
                forceRender = true;
            }
            {
                RawTerminal raw;
                if (keyAvailable()) {
                    const int key = readKey();
                    if (key < 0) {
                        quit = true;
                        break;
                    }
                    if (key == 3 || key == 27
                        || std::tolower(key) == 'q') {
                        if (confirmQuit()) {
                            quit = true;
                            break;
                        }
                    }
                }
            }
            const auto now = std::chrono::steady_clock::now();
            if (now >= nextReconnect) {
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
            std::this_thread::sleep_for(50ms);
            continue;
        }
        reconnectNotice = false;

        if (firstRender || forceRender
            || view.generation != lastGeneration) {
            const bool hadError = view.lastError.has_value();
            render(view, options.color, options.plain, lastPrintedHand);
            if (hadError) session.dismissError();
            lastGeneration = view.generation;
            firstRender = false;
            forceRender = false;
        }

        // 渲染期间若已有新消息到达，先重绘，避免用旧视图进入菜单。
        if (session.generation() != view.generation) {
            forceRender = true;
            continue;
        }

        if (view.table.has_value()
            && view.table->table.awaitingHumanAction) {
            const std::uint64_t handId = view.table->meta.handId;
            const std::uint64_t tableSeq = view.table->meta.tableSeq;
            const int result = runActionMenu(session, view);
            if (result == kMenuQuit) {
                quit = true;
            } else if (result == kMenuSent) {
                // 等待服务端确认/新视图，避免旧视图再次弹出行动菜单。
                waitForTableUpdate(session, handId, tableSeq);
            }
            forceRender = true;
            continue;
        }

        if (view.table.has_value()
            && !view.table->table.roundEnded) {
            const int key =
                waitMenu({{'1', "Status"}}, session, view.generation);
            if (key == kMenuQuit) quit = true;
            forceRender = true;
            continue;
        }

        const std::vector<UiEntry> entries = buildMenu(view);
        std::vector<MenuEntry> menu;
        menu.reserve(entries.size());
        for (const UiEntry& entry : entries) {
            menu.push_back({entry.key, entry.label});
        }
        const int key = waitMenu(menu, session, view.generation);
        if (key == kMenuQuit) {
            quit = true;
            continue;
        }
        if (key == kMenuRefresh) {
            forceRender = true;
            continue;
        }
        for (const UiEntry& entry : entries) {
            if (entry.key == key) {
                executeMenuAction(entry.action, session, view);
                if (entry.action != UiAction::Status) {
                    // 给服务端一个更新窗口，避免下一次菜单仍基于旧状态。
                    session.waitForChange(500ms);
                }
                break;
            }
        }
        forceRender = true;
    }

    session.close();
    return 0;
}

} // namespace holdem::cli
