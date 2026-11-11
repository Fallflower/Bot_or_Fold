#include "tableText.h"

#include "card.h"

#include <iomanip>
#include <string>
#include <vector>

namespace holdem {

namespace {

std::string rankText(int rank) {
    if (rank < 0) return "?";
    return num2str(static_cast<CARDNUM>(rank));
}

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
    const auto defining = [&](std::size_t index) -> std::string {
        return index < data.definingRanks.size()
            ? rankText(data.definingRanks[index])
            : "?";
    };
    const std::string kicker =
        data.hasKicker() ? " (kicker " + rankText(data.kickerRank) + ")"
                         : std::string();

    switch (data.rank) {
    case HIGH_CARD:
        return "High: " + defining(0);
    case ONE_PAIR:
        return "Pair: " + defining(0) + kicker;
    case TWO_PAIR:
        return "Two Pair: " + defining(0) + " " + defining(1) + kicker;
    case THREE_OF_A_KIND:
        return "Trips: " + defining(0) + kicker;
    case STRAIGHT:
        return "Straight: " + defining(0) + "-high";
    case FLUSH:
        return "Flush: " + defining(0) + "-high";
    case FULL_HOUSE:
        return "Full House: " + defining(0) + " over " + defining(1);
    case FOUR_OF_A_KIND:
        return "Quads: " + defining(0) + kicker;
    case STRAIGHT_FLUSH:
        return data.royalFlush
            ? "Royal Flush"
            : "Straight Flush: " + defining(0) + "-high";
    }
    return "Unknown";
}

void printTableSnapshot(std::ostream& out, const TableSnapshot& table) {
    const int viewer = table.humanPlayerIndex;
    const int active = table.activePlayerIndex;

    out << "================================================================\n";
    out << "  Public: \n";
    std::vector<Card<CARDNUM>> publicCards;
    publicCards.reserve(table.publicCards.size());
    for (const CardSnapshot& card : table.publicCards) {
        publicCards.push_back(cardFromSnapshot(card));
    }
    printCards(out, publicCards, "\t    ");

    out << "   State:  " << table.state << "\n";
    out << "     Pot:  " << table.pot << "\n";
    if (table.sidePots.size() > 1) {
        for (std::size_t i = 0; i < table.sidePots.size(); ++i) {
            const SidePot& pot = table.sidePots[i];
            out << "     " << (i == 0 ? "Main" : "Side#" + std::to_string(i))
                << ": " << pot.amount << " chips [";
            for (std::size_t j = 0; j < pot.eligiblePlayers.size(); ++j) {
                if (j > 0) out << ",";
                out << pot.eligiblePlayers[j];
            }
            out << "]\n";
        }
    }
    out << "----------------------------------------------------------------\n";

    for (const PlayerSnapshot& player : table.players) {
        out << (player.active ? " *" : "  ");
        out << std::left << std::setw(4) << player.name;
        out << " (" << player.position << ")";
        out << std::right << std::setw(5) << player.chips << " :\t";
        for (const CardSnapshot& card : player.cards) {
            out << cardFromSnapshot(card) << ' ';
        }
        out << std::right << std::setw(5) << player.committed << "\t";

        if (player.hasLastAction
            && player.lastAction.stateCode == table.stateCode) {
            out << player.lastAction;
        } else if (player.folded) {
            out << std::left << std::setw(14) << "(fold)  .";
        } else {
            out << std::left << std::setw(14) << "......  .";
        }
        if (player.handType.has_value()) {
            out << "  " << handTypeDisplayText(*player.handType);
        }
        out << "\n";
    }

    out << "================================================================\n";
    if (table.roundEnded) {
        out << "Hand ended." << std::endl;
        return;
    }
    if (active >= 0 && active != viewer
        && active < static_cast<int>(table.players.size())) {
        out << table.players[static_cast<std::size_t>(active)].name
            << " is thinking..." << std::endl;
        return;
    }
    if (viewer >= 0 && viewer < static_cast<int>(table.players.size())) {
        const PlayerSnapshot& own =
            table.players[static_cast<std::size_t>(viewer)];
        if (own.handType.has_value()) {
            out << "Your handType is: "
                << handTypeDisplayText(*own.handType) << std::endl;
        } else if (own.folded) {
            out << "You folded." << std::endl;
        }
    }
}

} // namespace holdem
