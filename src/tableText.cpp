#include "tableText.h"

#include "card.h"
#include "cliText.h"

#include <algorithm>
#include <iomanip>
#include <string>
#include <vector>

namespace holdem {

namespace {

Card<CARDNUM> cardFromSnapshot(const CardSnapshot& snapshot) {
    if (!snapshot.visible || snapshot.rank < 0 || snapshot.suit < 0) {
        return Card<CARDNUM>();
    }
    Card<CARDNUM> card(static_cast<CARDNUM>(snapshot.rank),
                       static_cast<SUIT>(snapshot.suit));
    card.show = true;
    return card;
}

} // namespace

std::string handTypeDisplayText(const HandTypeDisplayData& data) {
    return cli::handTypeText(data, cli::chineseLanguage());
}

void printTableSnapshot(std::ostream& out, const TableSnapshot& table) {
    const int viewer = table.humanPlayerIndex;
    const int active = table.activePlayerIndex;

    std::size_t nameWidth = 6;
    std::size_t positionWidth = 4;
    for (const PlayerSnapshot& player : table.players) {
        nameWidth = std::max(nameWidth, cli::displayWidth(player.name));
        positionWidth = std::max(
            positionWidth, cli::displayWidth(cli::positionText(player.position, cli::chineseLanguage())));
    }

    out << "================================================================\n";
    out << "  公共牌：\n";
    std::vector<Card<CARDNUM>> publicCards;
    publicCards.reserve(table.publicCards.size());
    for (const CardSnapshot& card : table.publicCards) {
        publicCards.push_back(cardFromSnapshot(card));
    }
    printCards(out, publicCards, "\t    ");

    out << holdem::cli::tr("   State:  ", "  阶段：  ") << cli::streetText(table.state, cli::chineseLanguage()) << "\n";
    out << holdem::cli::tr("     Pot:  ", "  底池：  ") << table.pot << "\n";
    if (table.sidePots.size() > 1) {
        for (std::size_t i = 0; i < table.sidePots.size(); ++i) {
            const SidePot& pot = table.sidePots[i];
            out << "    " << (i == 0 ? holdem::cli::tr("Main", "主池") : holdem::cli::tr("Side pot", "边池") + std::to_string(i))
                << "：" << pot.amount << holdem::cli::tr(" chips [", " 筹码 [");
            for (std::size_t j = 0; j < pot.eligiblePlayers.size(); ++j) {
                if (j > 0) out << ",";
                out << pot.eligiblePlayers[j];
            }
            out << "]\n";
        }
    }
    out << "----------------------------------------------------------------\n";

    for (const PlayerSnapshot& player : table.players) {
        std::string action = holdem::cli::tr("waiting", "等待");
        if (player.hasLastAction
            && player.lastAction.stateCode == table.stateCode) {
            if (player.lastAction.act == CALL
                && player.lastAction.betAmount == 0) {
                action = holdem::cli::tr("Check", "过牌");
            } else {
                action = cli::actionText(player.lastAction.act, cli::chineseLanguage());
                if (player.lastAction.act != FOLD) {
                    action += " " + std::to_string(player.lastAction.betAmount);
                }
            }
        } else if (player.folded) {
            action = holdem::cli::tr("Folded", "已弃牌");
        }

        out << (player.active ? " *" : "  ");
        out << cli::padRight(player.name, nameWidth);
        out << " (" << cli::padRight(cli::positionText(player.position, cli::chineseLanguage()),
                                     positionWidth) << ") ";
        out << cli::padLeft(std::to_string(player.chips), 5) << " :\t";
        for (const CardSnapshot& card : player.cards) {
            out << cardFromSnapshot(card) << ' ';
        }
        out << "\t" << cli::padLeft(std::to_string(player.committed), 4)
            << "  " << cli::padRight(action, 14);
        if (player.handType.has_value()) {
            out << "  " << handTypeDisplayText(*player.handType);
        }
        out << "\n";
    }

    out << "================================================================\n";
    if (table.roundEnded) {
        out << holdem::cli::tr("Hand ended.", "本手结束。") << std::endl;
        return;
    }
    if (active >= 0 && active != viewer
        && active < static_cast<int>(table.players.size())) {
        out << table.players[static_cast<std::size_t>(active)].name
            << holdem::cli::tr(" is thinking...", " 正在思考...") << std::endl;
        return;
    }
    if (viewer >= 0 && viewer < static_cast<int>(table.players.size())) {
        const PlayerSnapshot& own =
            table.players[static_cast<std::size_t>(viewer)];
        if (own.handType.has_value()) {
            out << holdem::cli::tr("Your handType is: ", "你的牌型：") << handTypeDisplayText(*own.handType)
                << std::endl;
        } else if (own.folded) {
            out << holdem::cli::tr("You folded.", "你已弃牌。") << std::endl;
        }
    }
}

} // namespace holdem
