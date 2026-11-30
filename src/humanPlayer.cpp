#include "humanPlayer.h"
#include "assistant.h"
#include "cliText.h"

#include <algorithm>
#include <cctype>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

template<typename NumT>
ACTION HumanPlayer<NumT>::makeAction(const gameInfo<NumT>& info, int &betAmount)
{
    std::vector<std::pair<std::string, char>> items;
    char key = '1';
    for (auto act : info.legalActions) {
        switch (act) {
        case FOLD:
            items.emplace_back(holdem::cli::tr("Fold", "弃牌"), key++);
            break;
        case CALL:
            if (info.chipsToCall > 0) {
                items.emplace_back(
                    holdem::cli::tr("Call ", "跟注 ") + std::to_string(info.chipsToCall), key++);
            } else {
                items.emplace_back(holdem::cli::tr("Check", "过牌"), key++);
            }
            break;
        case RAISE:
            items.emplace_back(holdem::cli::tr("Raise", "加注"), key++);
            break;
        }
    }
    items.emplace_back(holdem::cli::tr("QUIT", "退出"), 'q');

    std::size_t labelWidth = 0;
    for (const auto& item : items) {
        labelWidth = std::max(
            labelWidth, holdem::cli::displayWidth(item.first));
    }
    labelWidth += 2;
    constexpr std::size_t keyWidth = 5;
    const std::size_t borderWidth = 4 + labelWidth + keyWidth + 4;
    const std::string border(borderWidth, '=');

    std::cout << border << std::endl;
    for (const auto& item : items) {
        std::cout << "=== "
                  << holdem::cli::padRight(item.first, labelWidth)
                  << holdem::cli::padLeft(
                         std::string("[") + item.second + "]",
                         keyWidth)
                  << " ===" << std::endl;
    }
    std::cout << border << std::endl;

    std::string choices;
    for (char j = '1'; j < key; j++) choices += j;
    choices += "q\x1b";

    int k = Choice(holdem::cli::tr("Please Choose: ", "请选择：").c_str(), choices.c_str());
    if (k == '\x1b' || std::tolower(k) == 'q') exit(0);
    if (k < '1' || k >= key) exit(0);

    int idx = k - '1';

    switch (info.legalActions[idx]) {
    case FOLD:
        return FOLD;
    case CALL:
        return CALL;
    case RAISE: {
        std::cout << holdem::cli::tr("Bet Amount: ", "加注额：") << std::flush;
        std::cin >> betAmount;
        return RAISE;
    }
    }
    return FOLD;
}

template class HumanPlayer<CARDNUM>;
template class HumanPlayer<SHORT_CARDNUM>;
