// Included by game.cpp so template definitions share explicit instantiation.

template<typename NumT>
void Game<NumT>::show(std::ostream& out) const {
    out << "================================================================" << std::endl;
    out << holdem::cli::tr("  Public: ", "  公共牌：") << std::endl;
    out << "\t\t\t";
    for (auto c : deck_.getPubCards()) out << c.toString() << " ";
    out << std::endl;
    out << holdem::cli::tr("   State:  ", "  阶段：  ") << holdem::cli::streetText(stateStr[stateCode], holdem::cli::chineseLanguage()) << std::endl;
    out << holdem::cli::tr("     Pot:  ", "  底池：  ") << getPot() << std::endl;
    if (stateCode >= 3 || isEnd()) {
        auto sidePots = calculateSidePots();
        if (sidePots.size() > 1) {
            for (size_t pi = 0; pi < sidePots.size(); pi++) {
                out << "    ";
                if (pi == 0) out << holdem::cli::tr("Main", "主池");
                else out << holdem::cli::tr("Side pot", "边池") << pi;
                out << holdem::cli::tr(": ", "：")
                    << sidePots[pi].amount
                    << holdem::cli::tr(" chips [", " 筹码 [");
                for (size_t j = 0; j < sidePots[pi].eligiblePlayers.size(); j++) {
                    if (j > 0) out << ",";
                    out << sidePots[pi].eligiblePlayers[j];
                }
                out << "]" << std::endl;
            }
        }
    }
    out << "----------------------------------------------------------------" << std::endl;
    std::size_t nameWidth = 6;
    std::size_t positionWidth = 4;
    for (int i = 0; i < playerNum; ++i) {
        nameWidth = std::max(
            nameWidth, holdem::cli::displayWidth(players[i]->getName()));
        positionWidth = std::max(
            positionWidth,
            holdem::cli::displayWidth(holdem::cli::positionText(pos[i], holdem::cli::chineseLanguage())));
    }
    auto win_rate = calcWinRate(20000);
    for (int i = 0; i < playerNum; i++) {
        if (i == active) out << " *";
        else out << "  ";
        out << holdem::cli::padRight(players[i]->getName(), nameWidth);
        out << " ("
            << holdem::cli::padRight(
                   holdem::cli::positionText(pos[i], holdem::cli::chineseLanguage()), positionWidth)
            << ") ";
        out << holdem::cli::padLeft(std::to_string(players[i]->getChips()), 5)
            << holdem::cli::tr(" chips:\t", " 筹码:\t");
        for (int j = 0; j < 2; j++)
            out << hands[i][j].toString() << ' ';
        out << "\t" << getPlayerCommited(i);
        const std::string hand = holdem::handTypeDisplayText(
            HandType<NumT>::evaluate(getHands(i)).displayData());
        if (ftag[i])
            out << holdem::cli::tr("\t(fold)\t", "\t已弃牌\t") << hand;
        else
            out << "\t" << std::fixed << std::setprecision(2)
                << win_rate[i] << "%\t" << hand;
        out << std::endl;
    }
    out << "================================================================" << std::endl;
}

template<typename NumT>
void Game<NumT>::showPlayerView(std::ostream& out) const {
    // 单机 CLI 与在线 CLI 共用同一套按座位脱敏的文本排版。
    holdem::printTableSnapshot(out, snapshotForSeat(localViewSeat_));
}
