#ifndef __CLIMENU_H__
#define __CLIMENU_H__
#include "cliText.h"
#include "position.h"
#include <iostream>
#ifdef _WIN32
#include <windows.h>
inline void clearScreen() {
    HANDLE hConsole = GetStdHandle(STD_OUTPUT_HANDLE);
    COORD coordScreen = {0, 0};
    DWORD charsWritten;
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    DWORD consoleSize;

    GetConsoleScreenBufferInfo(hConsole, &csbi);
    consoleSize = csbi.dwSize.X * csbi.dwSize.Y;

    // 填充空格
    FillConsoleOutputCharacter(hConsole, ' ', consoleSize, coordScreen, &charsWritten);

    // 重置颜色属性
    FillConsoleOutputAttribute(hConsole, csbi.wAttributes, consoleSize, coordScreen, &charsWritten);

    // 光标回到左上角
    SetConsoleCursorPosition(hConsole, coordScreen);
}
#else   //Linux/macOS
#include <locale.h>
inline void clearScreen() {
    std::cout << "\033[2J\033[H";
}
#endif

inline void setConsoleToUTF8() {
#ifdef _WIN32
    // Windows系统
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    
    // 还需要设置标准输出模式以支持UTF-8
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut != INVALID_HANDLE_VALUE) {
        DWORD dwMode = 0;
        GetConsoleMode(hOut, &dwMode);
        dwMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
        SetConsoleMode(hOut, dwMode);
    }
#else
    // Linux/macOS系统
    setlocale(LC_ALL, "en_US.UTF-8");
    std::locale::global(std::locale("en_US.UTF-8"));
    std::wcout.imbue(std::locale("en_US.UTF-8"));
    std::wcin.imbue(std::locale("en_US.UTF-8"));
#endif
}


inline void showPositionMenu(const Position& pos)
{
    std::cout << holdem::cli::tr("=== Select Position ======", "=== 选择你的位置 ==========") << std::endl;
    for (int i = 0; i < pos.getPlayerNum(); i++) {
        std::cout << "=== "
                  << holdem::cli::padRight(
                         holdem::cli::positionText(pos[i]), 6)
                  << " [" << i << "] ===" << std::endl;
    }
    std::cout << "==========================" << std::endl;
}

inline void showGameModeMenu() {
    std::cout << holdem::cli::tr("=== Select Game Mode =====", "=== 选择游戏模式 =========") << std::endl;
    std::cout << holdem::cli::tr("=== Standard    [1] ===", "=== 标准德州      [1] ===") << std::endl;
    std::cout << holdem::cli::tr("=== Short Deck  [2] ===", "=== 短牌          [2] ===") << std::endl;
    std::cout << holdem::cli::tr("=== QUIT         [Esc] ===", "=== 退出        [Esc] ===") << std::endl;
    std::cout << "==========================" << std::endl;
}

inline void ifContinueMenu() {
    std::cout << holdem::cli::tr("======= Next round? ======", "======= 再来一轮？ =======") << std::endl;
    std::cout << holdem::cli::tr("=== Yeees          [1] ===", "=== 继续          [1] ===") << std::endl;
    std::cout << holdem::cli::tr("=== Noooo    [Esc]/[2] ===", "=== 退出    [Esc]/[2] ===") << std::endl;
    std::cout << "==========================" << std::endl;
}

#endif
