#include "game.h"
#include "assistant.h"
#include "cliMenu.h"
#include "holdem/cli/online.h"
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <iostream>
#include <string>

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
            k = Choice("Please Choose:", "12\x1b");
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
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--connect" || argument == "--help"
            || argument == "-h") {
            return holdem::cli::runOnlineCli(argc, argv);
        }
    }

    setConsoleToUTF8();

    std::string name = (argc > 1) ? argv[1] : "";
    int pn = 0;
    int chips = 0;
    int hppi = -1;
    int mode = 0;
    if (argc > 2 && !parseStrictInt(argv[2], pn)) {
        std::cerr << "Invalid player count.\n";
        return 2;
    }
    if (argc > 3 && !parseStrictInt(argv[3], chips)) {
        std::cerr << "Invalid initial chips.\n";
        return 2;
    }
    if (argc > 4 && !parseStrictInt(argv[4], hppi)) {
        std::cerr << "Invalid human position.\n";
        return 2;
    }
    if (argc > 5 && !parseStrictInt(argv[5], mode)) {
        std::cerr << "Invalid game mode.\n";
        return 2;
    }

    if (name.empty()) {
        std::cout << " Player Name:" << std::flush;
        std::cin >> name;
    }
    if (!pn) {
        std::cout << " Players Num:" << std::flush;
        std::cin >> pn;
    }
    if (!chips) {
        std::cout << " Initial Chips:" << std::flush;
        std::cin >> chips;
    }
    if (pn < 2 || pn > 23) {
        std::cerr << "Player count must be between 2 and 23.\n";
        return 2;
    }
    if (chips < 2 || chips > 100000000) {
        std::cerr << "Initial chips must be between 2 and 100000000.\n";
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
        k = Choice("Please Choose:", "12\x1b");
        switch (k)
        {
        case '1': mode = 1; break;
        case '2': mode = 2; break;
        default: exit(0);
        }
    }

    if (mode == 2 && pn > 15) {
        std::cerr << "Short Deck supports at most 15 players.\n";
        return 2;
    }
    if (hppi < 0 || hppi >= pn) {
        std::cerr << "Human position is out of range.\n";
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