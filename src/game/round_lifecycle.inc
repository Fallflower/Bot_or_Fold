// Included by game.cpp so template definitions share explicit instantiation.

template<typename NumT>
TableSnapshot Game<NumT>::snapshotForSeat(int viewerSeat) const {
    if (viewerSeat < -1 || viewerSeat >= playerNum) {
        throw Error(102, "System Error: view seat is out of range");
    }
    TableSnapshot result;
    result.stateCode = stateCode;
    result.state = stateStr[stateCode];
    result.pot = getPot();
    result.dealerIndex = dealer;
    result.activePlayerIndex = isEnd() ? -1 : active;
    result.humanPlayerIndex = viewerSeat;
    result.roundEnded = isEnd();
    result.roundSettled = roundSettled;
    result.awaitingHumanAction =
        !isEnd() && viewerSeat >= 0 && active == viewerSeat;
    if (!isEnd() && viewerSeat >= 0 && viewerSeat == active) {
        result.decision = decisionRequest();
    }

    for (const auto& card : deck_.getPubCards()) {
        CardSnapshot cardView;
        cardView.visible = card.show;
        if (cardView.visible) {
            cardView.rank = static_cast<int>(card.getNum());
            cardView.suit = static_cast<int>(card.getSuit());
        }
        result.publicCards.push_back(cardView);
    }

    int nonFoldedPlayers = 0;
    for (int i = 0; i < playerNum; ++i) {
        if (!ftag[i]) ++nonFoldedPlayers;
    }
    // 只有至少两名未弃牌玩家进入比牌时才公开底牌；其他人全部弃牌时，
    // 最后赢家亮牌属于主动 show，当前协议不提供该动作，因此保持隐藏。
    const bool showdown = isEnd() && nonFoldedPlayers >= 2;

    for (int i = 0; i < playerNum; i++) {
        PlayerSnapshot playerView;
        playerView.index = i;
        playerView.name = players[i]->getName();
        playerView.position = pos[i];
        playerView.chips = players[i]->getChips();
        playerView.committed = getPlayerCommited(i);
        playerView.folded = ftag[i];
        playerView.allIn = atag[i];
        playerView.active = !isEnd() && i == active;
        playerView.human = viewerSeat >= 0 && i == viewerSeat;
        playerView.lastAction = players[i]->getLastAction();
        playerView.hasLastAction = playerView.lastAction.id >= 0;

        // 自己的底牌始终可见；即使已弃牌，结束阶段也应能看到自己的牌。
        // 其他玩家仅在真正比牌（至少两名未弃牌）时公开。
        const bool revealCards = (viewerSeat >= 0 && i == viewerSeat)
            || (showdown && !ftag[i]);
        if (revealCards)
            playerView.handType = HandType<NumT>::evaluate(getHands(i)).displayData();
        for (const auto& card : hands[i]) {
            CardSnapshot cardView;
            cardView.visible = revealCards;
            if (revealCards) {
                cardView.rank = static_cast<int>(card.getNum());
                cardView.suit = static_cast<int>(card.getSuit());
            }
            playerView.cards.push_back(cardView);
        }
        result.players.push_back(std::move(playerView));
    }

    result.sidePots = calculateSidePots();
    if (isEnd()) {
        result.pot = 0;
        for (const SidePot& sidePot : result.sidePots)
            result.pot += sidePot.amount;
    }
    return result;
}

template<typename NumT>
TableSnapshot Game<NumT>::snapshot() const {
    TableSnapshot result = snapshotForSeat(localViewSeat_);
    // 兼容离线前端：本地视图在未结束时仍携带当前行动的决策信息。
    // 在线视图请使用 snapshotForSeat(seat)，非行动座位不会收到 decision。
    if (localViewSeat_ >= 0 && !isEnd()) {
        result.decision = decisionRequest();
    }
    return result;
}

template<typename NumT>
RoundResult Game<NumT>::settleRound() {
    if (!isEnd()) return {};
    if (roundSettled) return roundResult_;

    roundResult_ = {};
    roundResult_.settled = true;
    std::vector<int> contributions(static_cast<size_t>(playerNum));
    std::vector<bool> folded(static_cast<size_t>(playerNum));
    for (int i = 0; i < playerNum; ++i) {
        contributions[static_cast<size_t>(i)] = getPlayerCommited(i);
        folded[static_cast<size_t>(i)] = ftag[i];
    }
    holdem::PotCalculation calculation = holdem::calculatePots(contributions, folded);
    const auto& sidePots = calculation.pots;

    for (const PlayerAward& refund : calculation.refunds) {
        if (refund.playerIndex < 0 || refund.playerIndex >= playerNum
            || refund.amount <= 0) continue;
        players[refund.playerIndex]->addChips(refund.amount);
        roundResult_.refunds.push_back(refund);
        if (g_log) {
            g_log->writeLine(players[refund.playerIndex]->getName()
                + " - uncalled bet returned: "
                + std::to_string(refund.amount) + " chips");
        }
    }

    for (size_t pi = 0; pi < sidePots.size(); pi++) {
        const auto& sidePot = sidePots[pi];
        PotResult potResult;
        potResult.amount = sidePot.amount;
        potResult.eligiblePlayers = sidePot.eligiblePlayers;
        potResult.winners = getWinners(sidePot.eligiblePlayers);
        if (potResult.winners.empty()) continue;

        // 奇数筹码从按钮左手第一位赢家开始逐人分配，而不是按座位
        // 编号把全部余数给第一个人。
        const int firstLeftOfDealer = (dealer + 1) % playerNum;
        std::sort(potResult.winners.begin(), potResult.winners.end(),
                  [firstLeftOfDealer, count = playerNum](int left, int right) {
            const int leftOrder =
                (left - firstLeftOfDealer + count) % count;
            const int rightOrder =
                (right - firstLeftOfDealer + count) % count;
            return leftOrder < rightOrder;
        });
        const int share = sidePot.amount / static_cast<int>(potResult.winners.size());
        const int remainder = sidePot.amount - share * static_cast<int>(potResult.winners.size());
        for (size_t i = 0; i < potResult.winners.size(); i++) {
            const int award = share + (static_cast<int>(i) < remainder ? 1 : 0);
            const int winner = potResult.winners[i];
            players[winner]->addChips(award);
            potResult.awards.push_back({winner, award});
        }

        if (g_log) {
            const std::string potLabel = pi == 0 ? "Main pot" : "Side pot " + std::to_string(pi);
            std::string logStr = potLabel + " (" + std::to_string(sidePot.amount) + " chips) - eligible: [";
            for (size_t i = 0; i < sidePot.eligiblePlayers.size(); i++) {
                if (i > 0) logStr += ", ";
                logStr += players[sidePot.eligiblePlayers[i]]->getName();
            }
            logStr += "] - winners: ";
            for (size_t i = 0; i < potResult.winners.size(); i++) {
                if (i > 0) logStr += ", ";
                logStr += players[potResult.winners[i]]->getName();
            }
            g_log->writeLine(logStr);
        }
        roundResult_.pots.push_back(std::move(potResult));
    }

    for (int i = 0; i < playerNum; ++i) {
        if (players[i]->getChips() != 0) continue;
        const SeatKind kind = seatKinds_[i];
        const bool shouldRebuy =
            (kind == SeatKind::LocalHuman && rules_.autoRebuyLocalOnBust)
            || (kind == SeatKind::RemoteHuman && rules_.autoRebuyRemoteOnBust);
        if (!shouldRebuy) continue;

        players[i]->setChips(inic);
        if (kind == SeatKind::LocalHuman) {
            roundResult_.humanToppedUp = true;
            if (g_log)
                g_log->writeLine("Unfortunately, you lost all chips. Chips Topped up.");
        } else if (g_log) {
            g_log->writeLine(players[i]->getName()
                + " busted and was re-bought.");
        }
    }
    roundSettled = true;
    return roundResult_;
}

template<typename NumT>
void Game<NumT>::afterEnd() {
    if (!isEnd()) return;

    // 终端输出
    std::cout << holdem::cli::tr("Game Over! Final Results:", "本局结束！最终结果：") << std::endl;
    show();
    const RoundResult result = settleRound();

    for (size_t pi = 0; pi < result.pots.size(); pi++) {
        const auto& pot = result.pots[pi];
        const std::string potLabel =
            (pi == 0) ? holdem::cli::tr("Main", "主池") : (holdem::cli::tr("Side pot ", "边池 ") + std::to_string(pi));
        std::cout << potLabel << holdem::cli::tr(" (", "（")
                  << pot.amount
                  << holdem::cli::tr(" chips) - ", " 筹码） - ");
        for (size_t i = 0; i < pot.awards.size(); i++) {
            if (i > 0) std::cout << holdem::cli::tr(", ", "，");
            std::cout << players[pot.awards[i].playerIndex]->getName()
                      << holdem::cli::tr(" won ", " 赢得 ") << pot.awards[i].amount;
        }
        std::cout << std::endl;
    }

    if (result.humanToppedUp) {
        std::cout << holdem::cli::tr("Unfortunately, you lost all chips. Chips Topped up.", "你的筹码已耗尽，已自动重新买入。") << std::endl;
    }
}

template<typename NumT>
void Game<NumT>::nextRound() {
    if (g_log) g_log->writeLine("--- New Round ---");
    stateCode = 0;
    roundSettled = false;
    roundResult_ = {};
    dealer = (dealer + 1) % playerNum;
    active = (dealer + 3) % playerNum;
    reset_tags();
    pos.step();
    for (int i = 0; i < playerNum; i++) {
        players[i]->addActionHistory(actInfo());
        if (seatKinds_[i] == SeatKind::Bot && rules_.topUpBotsEachHand
            && players[i]->getChips() < inic) {
            players[i]->setChips(inic);  // 每轮给 Bot 补筹码
        }
    }
    init_blinds();
    deck_.reset();
    deck_.shuffle(rng_);
    deck_.deal(playerNum, hands);
    if (isEnd()) deck_.setShow(stateCode);
    if (localViewSeat_ >= 0) {
        hands[localViewSeat_][0].show = 1;
        hands[localViewSeat_][1].show = 1;
    }
}

// 显式实例化
