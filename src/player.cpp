#include "player.h"
#include "cliText.h"

std::ostream &actInfo::output(std::ostream &out) const {
    if (act == CALL && betAmount == 0) {
        out << holdem::cli::padRight(holdem::cli::tr("Check", "过牌"), 6);
    } else {
        out << holdem::cli::padRight(holdem::cli::actionText(act), 6);
        if (act == RAISE || act == CALL) {
            out << holdem::cli::padLeft(std::to_string(betAmount), 4);
        } else {
            out << holdem::cli::padRight(".", 4);
        }
    }
    return out;
}
