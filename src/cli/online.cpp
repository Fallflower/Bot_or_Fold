#include "holdem/cli/online.h"

#include "assistant.h"
#include "card.h"
#include "cliMenu.h"
#include "cliText.h"
#include "holdem/client/remote_session.h"
#include "holdem/client/demo_startup.h"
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
    std::string name = tr("Player", "玩家");
    std::string room;
    bool create = false;
    bool configSpecified = false;
    protocol::RoomConfig config;
    bool color = true;
    bool plain = false;
};

void printUsage(const char* program) {
    std::cout
        << tr("Usage: ", "用法：") << program << " --connect 主机[:端口] [选项]\n"
        << "  --name NAME                  玩家名称\n"
        << "  --room CODE                  直接加入房间（4 位数字）\n"
        << "  --create                     连接后创建房间\n"
        << "  --seats N                    房间座位 2..9（默认 2）\n"
        << "  --mode standard|short        游戏模式（默认 standard）\n"
        << "  --chips N                    初始筹码（默认 200）\n"
        << "  --bots                       空座补满机器人\n"
        << "  --no-color                   关闭牌面 ANSI 颜色\n"
        << "  --plain                      关闭清屏\n"
        << "  --lang auto|en|zh            界面语言（默认跟随系统）\n"
        << "  --help                       显示帮助\n";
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
            error = tr("invalid port in --connect", "--connect 端口无效");
            return false;
        }
        options.port = static_cast<std::uint16_t>(port);
    }
    if (options.host.empty()) {
        error = tr("--connect requires a host", "--connect 需要主机地址");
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
                error = std::string(tr("missing value for ", "缺少参数值：")) + name;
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
                error = tr("invalid --seats", "--seats 无效");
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
                error = tr("invalid --mode", "--mode 无效");
                return false;
            }
        } else if (argument == "--chips") {
            int chips = 0;
            if (!parseInt(next("--chips"), 2, 100000000, chips)) {
                error = tr("invalid --chips", "--chips 无效");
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
        } else if (argument == "--lang") {
            (void)next("--lang");
        } else if (argument.rfind("--lang=", 0) == 0) {
            // 语言已在入口预扫描并应用。
        } else {
            error = tr("unknown option: ", "未知参数：") + argument;
            return false;
        }
    }

    if (!sawConnect) {
        error = tr("--connect is required", "必须提供 --connect");
        return false;
    }
    if (options.create && !options.room.empty()) {
        error = tr("--room and --create cannot be combined", "--room 与 --create 不能同时使用");
        return false;
    }
    if (options.name.empty()) options.name = tr("Player", "玩家");
    return true;
}

std::string phaseName(client::SessionPhase phase) {
    switch (phase) {
    case client::SessionPhase::Disconnected: return tr("disconnected", "已断开");
    case client::SessionPhase::Connecting: return tr("connecting", "连接中");
    case client::SessionPhase::Lobby: return tr("lobby", "大厅");
    case client::SessionPhase::InRoom: return tr("in room", "房间中");
    case client::SessionPhase::InHand: return tr("in hand", "牌局中");
    case client::SessionPhase::Reconnecting: return tr("reconnecting", "重连中");
    }
    return tr("unknown", "未知");
}

std::string roomPhaseName(protocol::RoomPhase phase) {
    switch (phase) {
    case protocol::RoomPhase::Waiting: return tr("waiting", "等待中");
    case protocol::RoomPhase::InHand: return tr("in_hand", "牌局进行中");
    case protocol::RoomPhase::Settled: return tr("settled", "已结算");
    case protocol::RoomPhase::Closed: return tr("closed", "已关闭");
    }
    return tr("unknown", "未知");
}

std::string modeName(GameMode mode) {
    return mode == GameMode::ShortDeck ? tr("Short Deck", "短牌") : tr("standard", "标准");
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
        ownerSeat != room.seats.end()
            ? ownerSeat->name
            : (room.ownerId == view.playerId
                   ? tr("You", "你")
                   : "#" + std::to_string(room.ownerId));

    std::size_t nameWidth = 18;
    for (const protocol::RoomSeat& seat : room.seats) {
        nameWidth = std::max(
            nameWidth, holdem::cli::displayWidth(seat.name));
    }

    std::cout << "================================================================\n";
    std::cout << tr("  Room:   ", "  房间：  ") << room.roomCode
              << tr("    Phase: ", "    阶段：") << roomPhaseName(room.phase) << "\n";
    std::cout << tr("  Owner:  ", "  房主：  ") << ownerName
              << tr("    Mode: ", "    模式：") << modeName(room.config.mode)
              << tr("    Seats: ", "    座位：") << room.config.maxSeats
              << tr("    Chips: ", "    筹码：") << room.config.startingChips << "\n";
    std::cout << "----------------------------------------------------------------\n";
    std::cout << "  " << holdem::cli::padLeft(tr("Seat", "座位"), 4) << "  "
              << holdem::cli::padRight(tr("Player", "玩家"), nameWidth) << " "
              << holdem::cli::padRight(tr("Ready", "准备"), 6)
              << holdem::cli::padRight(tr("connect", "连接"), 6) << "机器人\n";
    std::vector<bool> occupied(static_cast<std::size_t>(room.config.maxSeats),
                               false);
    for (const protocol::RoomSeat& seat : room.seats) {
        if (seat.seat >= 0 && seat.seat < room.config.maxSeats) {
            occupied[static_cast<std::size_t>(seat.seat)] = true;
        }
        std::cout << "  " << holdem::cli::padLeft(std::to_string(seat.seat), 4)
                  << "  " << holdem::cli::padRight(seat.name, nameWidth) << " "
                  << holdem::cli::padRight(
                         seat.sittingOut ? tr("out", "暂离") : (seat.ready ? tr("yes", "是") : tr("no", "否")), 6)
                  << holdem::cli::padRight(seat.connected ? tr("yes", "是") : tr("no", "否"), 6)
                  << holdem::cli::padRight(seat.isBot ? tr("bot", "机器人") : "-", 6)
                  << (seat.playerId == view.playerId ? tr("  *You", "  *你") : "")
                  << '\n';
    }
    std::cout << tr("  Empty seats:", "  空座：");
    bool anyEmpty = false;
    for (int i = 0; i < room.config.maxSeats; ++i) {
        if (!occupied[static_cast<std::size_t>(i)]) {
            std::cout << ' ' << i;
            anyEmpty = true;
        }
    }
    if (!anyEmpty) std::cout << tr(" none", " 无");
    const auto own = std::find_if(
        room.seats.begin(), room.seats.end(),
        [&](const protocol::RoomSeat& seat) {
            return seat.playerId == view.playerId;
        });
    if (own != room.seats.end()) {
        std::cout << tr("    Your seat: ", "    你的座位：") << own->seat;
    } else {
        std::cout << tr("    You are not seated", "    你尚未入座");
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
    std::cout << tr("  Result hand #", "  第 ") << view.handResult->handId << tr(" hand result: ", " 手结果：");
    if (result.pots.empty()) std::cout << tr(" no pots", " 无底池");
    for (std::size_t pi = 0; pi < result.pots.size(); ++pi) {
        const PotResult& pot = result.pots[pi];
        std::cout << "\n    " << (pi == 0 ? tr("Main", "主池") : tr("Side pot", "边池"))
                  << " " << pot.amount << "：";
        for (const PlayerAward& award : pot.awards) {
            const PlayerSnapshot* player =
                view.table.has_value()
                ? playerAt(*view.table, award.playerIndex)
                : nullptr;
            std::cout << ' '
                      << (player != nullptr
                              ? player->name
                              : tr("Seat ", "座位 ") + std::to_string(award.playerIndex))
                      << " +" << award.amount;
        }
    }
    for (const PlayerAward& refund : result.refunds) {
        const PlayerSnapshot* player =
            view.table.has_value()
            ? playerAt(*view.table, refund.playerIndex)
            : nullptr;
        std::cout << "\n    退还 "
                  << (player != nullptr
                          ? player->name
                          : tr("Seat ", "座位 ") + std::to_string(refund.playerIndex))
                  << " +" << refund.amount;
    }
    if (result.humanToppedUp) std::cout << "\n    你已被重新买入";
    std::cout << '\n';
}

void render(const client::RemoteView& view, bool color, bool plain,
            std::uint64_t& lastPrintedHand) {
    if (!plain) clearScreen();
    std::cout << tr("== Bot or Fold Online ==", "== Bot or Fold 在线 ==") << '\n';
    std::cout << tr("Player: ", "玩家：") << view.playerName << " (#" << view.playerId
              << tr(")  Phase: ", ")  阶段：") << phaseName(view.phase);
    if (!view.roomCode.empty()) std::cout << tr("  Room: ", "  房间：") << view.roomCode;
    std::cout << '\n';

    if (view.lastError.has_value()) {
        std::cout << tr("[error ", "[错误 ") << static_cast<int>(view.lastError->code)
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
            std::cout << tr("Turn: to call=", "行动：需跟注 ") << decision.chipsToCall
                      << tr("  min raise=", "  最小加注 ") << decision.minRaise
                      << tr("  max=", "  最大 ") << decision.maxRaise
                      << tr("  deadline=", "  剩余 ")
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

// 菜单只读一个键；用户按键后再按回车时，回车会留在输入队列。
// 只在确实有待读换行时消费它，避免误把后续“默认值回车”吃掉。
void consumeMenuNewline() {
    if (!keyAvailable()) return;
    const int next = std::cin.peek();
    if (next == '\r' || next == '\n') {
        std::cin.get();
    }
}

struct MenuEntry {
    char key = 0;
    std::string label;
};

void printMenuPrompt(const std::vector<MenuEntry>& entries,
                     bool choicePrompt) {
    if (choicePrompt) {
        std::cout << tr("Please Choose: {", "请选择：{");
        for (const MenuEntry& entry : entries) {
            std::cout << entry.key << ' ';
        }
        std::cout << "q [Esc]}: " << std::flush;
        return;
    }
    std::cout << tr("Please Choose [", "请选择：[");
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (i > 0) std::cout << ' ';
        std::cout << entries[i].key;
    }
    std::cout << " q/Esc]: " << std::flush;
}

void printMenuEntries(const std::vector<MenuEntry>& entries,
                      bool includePrompt, bool choicePrompt = false,
                      std::string quitLabel = tr("QUIT", "退出"),
                      std::string quitKeyText = "[q]") {
    std::size_t labelWidth = holdem::cli::displayWidth(quitLabel);
    for (const MenuEntry& entry : entries) {
        labelWidth = std::max(
            labelWidth, holdem::cli::displayWidth(entry.label));
    }
    labelWidth += 2;
    constexpr std::size_t keyWidth = 5;  // 容纳 [1] 与 [Esc]
    const std::size_t borderWidth = 4 + labelWidth + keyWidth + 4;
    const std::string border(borderWidth, '=');

    const auto row = [&](const std::string& label,
                         const std::string& keyText) {
        std::cout << "=== " << holdem::cli::padRight(label, labelWidth)
                  << holdem::cli::padLeft(keyText, keyWidth)
                  << " ===\n";
    };

    std::cout << border << '\n';
    for (const MenuEntry& entry : entries) {
        row(entry.label, std::string("[") + entry.key + "]");
    }
    row(quitLabel, quitKeyText);
    std::cout << border << '\n';
    if (includePrompt) printMenuPrompt(entries, choicePrompt);
}

bool confirmQuit() {
    RawTerminal raw;
    std::cout << "\n退出？[y/N]：" << std::flush;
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

std::string actionTimerText(int remainingMs) {
    std::ostringstream value;
    value << std::fixed << std::setprecision(1)
          << (static_cast<double>(remainingMs) / 1000.0) << 's';
    return tr("Time left: ", "剩余时间：") + holdem::cli::padRight(value.str(), 6);
}

void printActionTimerInitial(int remainingMs) {
    std::cout << actionTimerText(remainingMs) << '\n';
}

// 提示行必须保持在终端最后一行，光标停在冒号后。更新计时器时
// 临时上移一行、清行重写，再恢复光标位置。
void printActionTimerUpdate(int remainingMs) {
    std::cout << "\033[s\033[1A\r\033[2K"
              << actionTimerText(remainingMs) << "\033[u" << std::flush;
}

int waitMenu(const std::vector<MenuEntry>& entries,
             client::RemoteSession& session,
             std::uint64_t renderedGeneration,
             bool choicePrompt = false,
             bool showTimer = false) {
    // 渲染后到进入等待之间可能已经有新消息；先比较版本号，避免漏掉更新。
    if (session.generation() != renderedGeneration) return kMenuRefresh;
    printMenuEntries(entries, false, choicePrompt);
    if (showTimer) {
        printActionTimerInitial(session.remainingActionMs());
    }
    printMenuPrompt(entries, choicePrompt);
    const auto finishTimer = [&] {
        if (showTimer) std::cout << '\n';
    };
    RawTerminal raw;
    for (;;) {
        if (session.generation() != renderedGeneration) {
            finishTimer();
            return kMenuRefresh;
        }
        if (showTimer) printActionTimerUpdate(session.remainingActionMs());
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
                    consumeMenuNewline();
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
    printMenuEntries(entries, false, false, tr("Back", "返回"), "[Esc]");
    const int key = Choice(tr("Please Choose: ", "请选择：").c_str(), options);
    if (key != 27) consumeMenuNewline();
    return key;
}

void createRoomFlow(client::RemoteSession& session) {
    std::string line;

    // 与 GUI 一致：先收集创建房间的参数，最后才创建房间；
    // 入座是创建成功之后的独立步骤。
    const int modeChoice = choiceSubmenu(
        {{'1', tr("Standard", "标准德州")}, {'2', tr("Short Deck", "短牌")}}, "12\x1b");
    if (modeChoice == 27 || std::tolower(modeChoice) == 'q') return;
    const GameMode mode = modeChoice == '2' ? GameMode::ShortDeck
                                            : GameMode::Standard;

    int chips = 200;
    if (!readLine(tr("Starting chips (default 200): ", "初始筹码（默认 200）："), line)) return;
    if (!line.empty() && !parseInt(line, 2, 100000000, chips)) {
        std::cout << "筹码数量无效。\n";
        return;
    }

    const int botsChoice = choiceSubmenu(
        {{'1', tr("No bots", "不补机器人")}, {'2', tr("Fill with bots", "空座补满机器人")}}, "12\x1b");
    if (botsChoice == 27 || std::tolower(botsChoice) == 'q') return;

    int capacity = 2;
    if (!readLine(tr("Room capacity (2-9, default 2): ", "房间座位数（2-9，默认 2）："), line)) return;
    if (!line.empty() && !parseInt(line, 2, 9, capacity)) {
        std::cout << "房间座位数无效。\n";
        return;
    }

    protocol::RoomConfig config;
    config.mode = mode;
    config.maxSeats = capacity;
    config.startingChips = chips;
    config.fillWithBots = botsChoice == '2';
    if (!session.createRoom(config)) {
        std::cout << "发送建房请求失败。\n";
    }
}

void joinRoomFlow(client::RemoteSession& session) {
    std::string code;
    if (!readLine(tr("Room code: ", "房间码（4 位数字）："), code)) return;
    if (code.empty()) return;
    if (!session.joinRoom(code)) {
        std::cout << "发送加入房间请求失败。\n";
    }
}

void sitFlow(client::RemoteSession& session, const client::RemoteView& view) {
    const int maxSeats = view.room.has_value()
        ? view.room->config.maxSeats
        : 9;
    std::string line;
    if (!readLine(tr("Seat (0-", "座位（0-") + std::to_string(maxSeats - 1) + "）：", line)) {
        return;
    }
    int seat = 0;
    if (!parseInt(line, 0, maxSeats - 1, seat)) {
        std::cout << "座位号无效。\n";
        return;
    }
    if (!session.sit(seat)) {
        std::cout << "发送入座请求失败。\n";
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
        items.push_back({nextKey++, tr("Fold", "弃牌"), 0});
    }
    if (hasAction(CALL)) {
        items.push_back(
            {nextKey++,
             decision.chipsToCall == 0
                 ? tr("Check", "过牌")
                 : tr("Call ", "跟注 ") + std::to_string(decision.chipsToCall),
             1});
    }
    if (hasAction(RAISE)) {
        items.push_back({nextKey++, tr("Raise", "加注"), 2});
        if (decision.maxRaise > 0) {
            items.push_back(
                {nextKey++, tr("All-in ", "全下 ") + std::to_string(decision.maxRaise),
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
        if (!readLine(tr("Bet Amount (min ", "加注额（最小 ") + std::to_string(decision.minRaise)
                          + tr(", max ", "，最大 ") + std::to_string(decision.maxRaise)
                          + "）：",
                      amountText)
            || !parseInt(amountText, 1, 2000000000, amount)
            || amount < decision.minRaise
            || amount > decision.maxRaise) {
            std::cout << "加注额无效。\n";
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
        std::cout << "发送行动失败。\n";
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
        entries.push_back({next++, UiAction::CreateRoom, tr("Create room", "创建房间")});
        entries.push_back({next++, UiAction::JoinRoom, tr("Join room", "加入房间")});
        entries.push_back({next++, UiAction::Status, tr("Status", "状态")});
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
            entries.push_back({next++, UiAction::Sit, tr("Sit down", "入座")});
        } else if (own->sittingOut) {
            entries.push_back({next++, UiAction::Sit, tr("Change seat", "换座")});
            entries.push_back({next++, UiAction::Stand, tr("Stand", "离座")});
            entries.push_back({next++, UiAction::Rebuy, tr("Re-buy", "重新买入")});
        } else if (!ready) {
            entries.push_back({next++, UiAction::Sit, tr("Change seat", "换座")});
            entries.push_back({next++, UiAction::Stand, tr("Stand", "离座")});
            entries.push_back({next++, UiAction::Ready, tr("Ready", "准备")});
        } else {
            entries.push_back({next++, UiAction::Unready, tr("Unready", "取消准备")});
        }
        // 房主必须先入座并准备；未准备成员会在开局时被服务器移除。
        if (room.ownerId == view.playerId && ready) {
            if (room.phase == protocol::RoomPhase::Waiting) {
                entries.push_back({next++, UiAction::Start, tr("Start game", "开始游戏")});
            } else if (room.phase == protocol::RoomPhase::Settled) {
                entries.push_back({next++, UiAction::Next, tr("Next hand", "下一手")});
            }
        }
    }
    entries.push_back({next++, UiAction::Status, tr("Status", "状态")});
    return entries;
}

void executeMenuAction(UiAction action, client::RemoteSession& session,
                       const client::RemoteView& view) {
    switch (action) {
    case UiAction::Sit:
        sitFlow(session, view);
        break;
    case UiAction::Stand:
        if (!session.stand()) std::cout << "发送离座请求失败。\n";
        break;
    case UiAction::Ready:
        if (!session.setReady(true)) {
            std::cout << "发送准备请求失败。\n";
        }
        break;
    case UiAction::Unready:
        if (!session.setReady(false)) {
            std::cout << "发送取消准备请求失败。\n";
        }
        break;
    case UiAction::Start:
        if (!session.startGame()) {
            std::cout << "发送开始游戏请求失败。\n";
        }
        break;
    case UiAction::Next:
        if (!session.nextHand()) {
            std::cout << "发送下一手请求失败。\n";
        }
        break;
    case UiAction::Rebuy:
        if (!session.rebuy()) {
            std::cout << "发送重新买入请求失败。\n";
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
    holdem::cli::applyLanguageOption(
        holdem::cli::languageOptionFromArgs(argc, argv));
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
        std::cerr << tr("connect failed: ", "连接失败：") << error << '\n';
        return 1;
    }
    if (!session.sendHello(options.name)) {
        std::cerr << "发送握手请求失败。\n";
        session.close();
        return 1;
    }

    const auto helloDeadline = std::chrono::steady_clock::now() + 5s;
    while (std::chrono::steady_clock::now() < helloDeadline) {
        const client::RemoteView view = session.snapshot();
        if (view.phase == client::SessionPhase::Lobby) break;
        if (view.lastError.has_value()) {
            std::cerr << tr("handshake failed: ", "握手失败：") << view.lastError->message << '\n';
            session.close();
            return 1;
        }
        session.waitForChange(50ms);
    }
    if (session.snapshot().phase != client::SessionPhase::Lobby) {
        std::cerr << "握手超时。\n";
        session.close();
        return 1;
    }

    if (options.create) {
        if (options.configSpecified) {
            if (!session.createRoom(options.config)) {
                std::cerr << "发送建房请求失败。\n";
                session.close();
                return 1;
            }
        } else {
            // 与 GUI 一致：先确定房间参数，再由房主真正创建，最后才落座。
            createRoomFlow(session);
        }
    } else if (!options.room.empty()) {
        if (!session.joinRoom(options.room)) {
            std::cerr << "发送加入房间请求失败。\n";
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

    client::RoomReadyFile demoReadyFile;
    while (!quit) {
        client::RemoteView view = session.snapshot();
        demoReadyFile.notify(view);
        if (view.phase == client::SessionPhase::Disconnected) {
            if (view.sessionToken.empty()) {
                std::cout << "连接已关闭。\n";
                break;
            }
            if (!reconnectNotice) {
                std::cout << "连接中断，正在重连……\n";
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
                    std::cout << tr("reconnect failed: ", "重连失败：") << reconnectError << '\n';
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
                waitMenu({{'1', tr("Status", "状态")}}, session, view.generation);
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
