#include "game.h"
#include "assistant.h"
#include "cliMenu.h"
#include "holdem/cli/online.h"
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

template<typename NumT>
void runGame(Position& pos, int chips, const std::string& name, int hppi) {
    GameLog log("game_log.txt");
    g_log = &log;

    Game<NumT> g(pos, chips, HumanPlayer<NumT>(name, chips), hppi);

    try {
        int flag = 1;
        while (flag) {
            g.show(log.stream());
            while (!g.isEnd()) {
                clearScreen();
                g.showPlayerView();
                g.toAct();
            }
            clearScreen();
            g.showPlayerView();
            g.afterEnd();
            log.flush();

            ifContinueMenu();
            int k = 0;
            k = Choice(holdem::cli::tr("Please Choose: ", "请选择：").c_str(), "12\x1b");
            switch (k)
            {
            case '1':
                g.nextRound();
                break;
            default:
                log.writeLine("=== Game Ended by User ===");
                flag = 0;
                break;
            }
        }
    } catch (const Error& e) {
        std::cerr << e.what() << std::endl;
        g.show();
        log.writeLine(std::string("=== Error: ===\n") + e.what() + "\n=== End Er ===");
        exit(static_cast<int>(e.code()));
    }
}

bool parseStrictInt(const char* text, int& value) {
    if (text == nullptr || *text == '\0') return false;
    errno = 0;
    char* end = nullptr;
    const long parsed = std::strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0'
        || parsed < INT_MIN || parsed > INT_MAX) {
        return false;
    }
    value = static_cast<int>(parsed);
    return true;
}

int main(int argc, char* argv[]) {
    holdem::cli::applyLanguageOption(
        holdem::cli::languageOptionFromArgs(argc, argv));
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--connect" || argument == "--help"
            || argument == "-h") {
            return holdem::cli::runOnlineCli(argc, argv);
        }
    }

    setConsoleToUTF8();

    std::vector<std::string> positional;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--lang") {
            ++i;
            continue;
        }
        if (argument.rfind("--lang=", 0) == 0) continue;
        positional.push_back(argument);
    }
    const auto positionalAt = [&](std::size_t index) -> const char* {
        return index < positional.size() ? positional[index].c_str() : nullptr;
    };

    std::string name = positionalAt(0) != nullptr ? positionalAt(0) : "";
    int pn = 0;
    int chips = 0;
    int hppi = -1;
    int mode = 0;
    if (positional.size() > 1 && !parseStrictInt(positionalAt(1), pn)) {
        std::cerr << "玩家人数无效。\n";
        return 2;
    }
    if (positional.size() > 2 && !parseStrictInt(positionalAt(2), chips)) {
        std::cerr << "初始筹码无效。\n";
        return 2;
    }
    if (positional.size() > 3 && !parseStrictInt(positionalAt(3), hppi)) {
        std::cerr << "人类玩家位置无效。\n";
        return 2;
    }
    if (positional.size() > 4 && !parseStrictInt(positionalAt(4), mode)) {
        std::cerr << "游戏模式无效。\n";
        return 2;
    }

    if (name.empty()) {
        std::cout << holdem::cli::tr(" Player Name:", " 玩家名称：") << std::flush;
        std::cin >> name;
    }
    if (!pn) {
        std::cout << holdem::cli::tr(" Players Num:", " 玩家人数：") << std::flush;
        std::cin >> pn;
    }
    if (!chips) {
        std::cout << holdem::cli::tr(" Initial Chips:", " 初始筹码：") << std::flush;
        std::cin >> chips;
    }
    if (pn < 2 || pn > 23) {
        std::cerr << "玩家人数必须在 2 到 23 之间。\n";
        return 2;
    }
    if (chips < 2 || chips > 100000000) {
        std::cerr << "初始筹码必须在 2 到 100000000 之间。\n";
        return 2;
    }
    Position pos(pn, pn-1);
    if (hppi < 0) {
        showPositionMenu(pos);
        std::cin >> hppi;
    }
    if (!mode) {
        showGameModeMenu();
        int k;
        k = Choice(holdem::cli::tr("Please Choose: ", "请选择：").c_str(), "12\x1b");
        switch (k)
        {
        case '1': mode = 1; break;
        case '2': mode = 2; break;
        default: exit(0);
        }
    }

    if (mode == 2 && pn > 15) {
        std::cerr << "短牌最多支持 15 名玩家。\n";
        return 2;
    }
    if (hppi < 0 || hppi >= pn) {
        std::cerr << "人类玩家位置超出范围。\n";
        return 2;
    }

    switch (mode) {
    case 1:
        runGame<CARDNUM>(pos, chips, name, hppi);
        break;
    case 2:
        runGame<SHORT_CARDNUM>(pos, chips, name, hppi);
        break;
    default:
        exit(0);
    }
    return 0;
}