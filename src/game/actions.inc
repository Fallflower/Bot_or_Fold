// Included by game.cpp so template definitions share explicit instantiation.

template<typename NumT>
DecisionRequest Game<NumT>::decisionRequest() const {
    DecisionRequest request;
    if (isEnd()) return request;

    request.playerIndex = active;
    request.human = localViewSeat_ >= 0 && active == localViewSeat_;
    request.chipsToCall = getChipsToCall();
    request.maxRaise = players[active]->getChips();

    if (request.chipsToCall < 0) {
        throw Error(5, "System Error: chipsToCall < 0");
    }
    const bool canRaise = raiseRights[active]
        && request.maxRaise > request.chipsToCall;
    if (request.chipsToCall == 0) {
        request.legalActions = {CALL};
    } else if (request.chipsToCall < request.maxRaise) {
        request.legalActions = {FOLD, CALL};
    } else {
        request.legalActions = {FOLD, CALL};
    }
    if (canRaise) {
        request.legalActions.push_back(RAISE);
    }

    if (std::find(request.legalActions.begin(), request.legalActions.end(), RAISE)
            != request.legalActions.end()) {
        const int fullRaiseMinimum =
            request.chipsToCall + lastFullRaiseSize;
        request.minRaise = std::min(fullRaiseMinimum, request.maxRaise);
    }
    return request;
}

template<typename NumT>
gameInfo<NumT> Game<NumT>::currentDecision() const {
    if (isEnd()) throw Error(7, "System Error: round has ended");

    const DecisionRequest request = decisionRequest();
    int activePlayers = 0;
    for (int i = 0; i < playerNum; i++)
        if (!ftag[i] && !atag[i]) activePlayers++;

    // Field-by-field assignment instead of a designated-initializer list:
    // designated initializers are C++20, which MSVC rejects under this
    // project's C++17 baseline and GCC only tolerates as an extension.
    gameInfo<NumT> info{};
    info.playerNum = playerNum;
    info.remainPlayerNum = activePlayers;
    info.stateCode = stateCode;
    info.pot = getPot();
    info.chipsToCall = request.chipsToCall;
    info.playerCommited = getPlayerCommited(active);
    info.winRate = calcEquity(active, 12288);
    info.positionStr = pos[active];
    info.handCards = hands[active];
    info.publicCards = getKnownPubCards();
    info.handType = HandType<NumT>::evaluate(getHands(active));
    info.legalActions = request.legalActions;
    info.raiseCount = raiseCount;

    info.minRaise = request.minRaise;
    info.maxRaise = request.maxRaise;
    info.currentBet = commit[stateCode];
    info.committedThisStreet = chips[active][stateCode];
    info.playersBehind = preflopSeatBehind(active);
    info.bigBlind = rules_.bigBlind;
    info.smallBlind = rules_.smallBlind;

    int nonFolded = 0;
    int limpers = 0;
    int minRemaining = INT_MAX;
    int minTotal = INT_MAX;
    for (int i = 0; i < playerNum; ++i) {
        if (ftag[i]) continue;
        ++nonFolded;
        const int remaining = players[i]->getChips();
        const int total = remaining + getPlayerCommited(i);
        minRemaining = std::min(minRemaining, remaining);
        minTotal = std::min(minTotal, total);
    }
    info.nonFoldedPlayers = nonFolded;
    info.effectiveStack = minRemaining == INT_MAX ? 0 : minRemaining;
    info.effectiveStackBB = (minTotal != INT_MAX && rules_.bigBlind > 0)
        ? static_cast<double>(minTotal) / rules_.bigBlind : 0.0;
    const int potNow = info.pot;
    info.spr = (potNow > 0 && minRemaining != INT_MAX)
        ? static_cast<double>(minRemaining) / potNow : 0.0;
    info.inPosition = seatInPosition(active);
    info.isPreflopAggressor = preflopAggressor_ == active;
    info.preflopAggressorBehind = (preflopAggressor_ >= 0
        && preflopAggressor_ < playerNum)
        ? preflopSeatBehind(preflopAggressor_) : -1;
    info.facingAllIn = (lastBet >= 0 && lastBet != active
        && lastBet < playerNum && !ftag[lastBet] && atag[lastBet]);
    for (const actInfo& action : handActions_) {
        if (action.stateCode == 0 && action.act == CALL
            && action.betAmount > 0) {
            ++limpers;
        }
    }
    info.limpers = limpers;
    return info;
}

template<typename NumT>
void Game<NumT>::fold() {
    ftag[active] = 1;
    checkState();
}

template<typename NumT>
void Game<NumT>::call(const int& amount) {
    chips[active][stateCode] += amount;
    ctag[active] = true;
    checkState();
}

template<typename NumT>
void Game<NumT>::bet(const int& chip) {
    const int previousCommit = commit[stateCode];
    const bool allIn = atag[active];
    chips[active][stateCode] += chip;
    const int newCommit = chips[active][stateCode];
    const int raiseSize = newCommit - previousCommit;
    commit[stateCode] = newCommit;

    // 只有达到上一次完整加注幅度的下注才重新开放所有玩家的加注权。
    // 不足幅度的 all-in 只提高跟注额，不恢复已行动玩家的 RAISE 权限。
    if (!allIn || raiseSize >= lastFullRaiseSize) {
        lastFullRaiseSize = raiseSize;
        for (int i = 0; i < playerNum; i++) {
            if (!ftag[i] && !atag[i]) raiseRights[i] = true;
        }
    }
    for (int i = 0; i < playerNum; i++) {
        if (!atag[i]) ctag[i] = false; // 加注将清空其他人的check tag
    }
    ctag[active] = true;
    raiseRights[active] = false;
    lastBet = active;
    raiseCount++;
    checkState();
}

template<typename NumT>
void Game<NumT>::applyAction(const ActionCommand& command) {
    int actidx = active;
    int sc = stateCode;
    int chipsToCall = getChipsToCall();
    int playerChips = players[active]->getChips();
    ACTION action = command.action;
    int betAmount = command.amount;

    switch (action) {
    default:
        throw Error(6, "System Error: Invalid action.");
    case FOLD:
        fold(); break;
    case CALL:
        if (chipsToCall >= playerChips) {
            atag[active] = true; // 全下跟注
            players[active]->setChips(0);
            betAmount = playerChips;
            call(playerChips);
        } else {
            players[active]->decChips(chipsToCall);
            betAmount = chipsToCall;
            call(chipsToCall);
        }
        break;
    case RAISE:
        if (betAmount > playerChips) {
            throw Error(10, "User Error: bet amount exceeds player chips.");
        }
        if (betAmount == playerChips) {
            atag[active] = true;
            players[active]->setChips(0);
            if (playerChips <= chipsToCall) { // 全下跟注
                action = CALL;
                call(playerChips);
                break;
            }
        } else if (betAmount <= chipsToCall) {
            throw Error(10, "User Error: Invalid bet amount.");
        } else {
            players[active]->decChips(betAmount);
        }
        bet(betAmount);
        break;
    }

    // 若本次动作刚好收街，checkState() 已为下一条街重置所有加注权；
    // 这里再清一次会把“上一街最后行动者”的新街加注权错误关闭。
    // 只在仍处于同一街时清理行动者的加注权。
    if (stateCode == sc) {
        raiseRights[actidx] = false;
    }
    // 最后记录操作历史，确保记录到准确的信息
    const actInfo record{actidx, sc, action, betAmount};
    players[actidx]->addActionHistory(record);
    handActions_.push_back(record);
    if (sc == 0 && action == RAISE) {
        preflopAggressor_ = actidx;
    }
    if (g_log) {
        std::string actStr = action2str(action);
        if (action == RAISE)
            actStr += " " + std::to_string(betAmount);
        g_log->writeLine("  [" + std::string(stateStr[sc]) + "] " + players[actidx]->getName() + ": " + actStr);
    }
}

template<typename NumT>
void Game<NumT>::submitAction(const ActionCommand& command) {
    if (isEnd()) throw Error(7, "System Error: round has ended");

    const auto request = decisionRequest();
    if (std::find(request.legalActions.begin(), request.legalActions.end(), command.action)
            == request.legalActions.end()) {
        throw Error(6, "System Error: action is not legal in the current state.");
    }
    if (command.action == RAISE
            && (command.amount < request.minRaise || command.amount > request.maxRaise)) {
        throw Error(10, "User Error: invalid bet amount.");
    }
    applyAction(command);
}

template<typename NumT>
SeatKind Game<NumT>::seatKind(int seat) const {
    if (seat < 0 || seat >= playerNum) {
        throw Error(102, "System Error: seat index is out of range");
    }
    return seatKinds_[static_cast<std::size_t>(seat)];
}

template<typename NumT>
void Game<NumT>::submitActionForSeat(int seat, const ActionCommand& command) {
    if (seat < 0 || seat >= playerNum) {
        throw Error(102, "System Error: seat index is out of range");
    }
    if (isEnd()) {
        throw Error(7, "System Error: round has ended");
    }
    if (seat != active) {
        throw Error(11, "System Error: action does not come from the active seat");
    }
    submitAction(command);
}

template<typename NumT>
void Game<NumT>::advanceBot() {
    if (isEnd()) throw Error(7, "System Error: round has ended");
    if (!isBotTurn()) throw Error(8, "System Error: active seat is not a bot.");

    const auto info = currentDecision();
    const DecisionRequest request = decisionRequest();
    int betAmount = 0;
    ACTION action = players[active]->makeAction(info, betAmount);

    // Bot 的启发式可能给出当前规则不允许的动作（例如短 all-in 后
    // 加注权已关闭，或加注额低于新的最小完整加注）。服务端/离线
    // 引擎都必须把它降级为合法的跟注或弃牌，而不是让回合卡住。
    const bool canRaise =
        std::find(request.legalActions.begin(), request.legalActions.end(),
                  RAISE) != request.legalActions.end();
    if (action == RAISE) {
        if (!canRaise) {
            action = CALL;
            betAmount = 0;
        } else {
            betAmount = std::clamp(
                betAmount, request.minRaise, request.maxRaise);
            if (betAmount <= request.chipsToCall) {
                action = CALL;
                betAmount = 0;
            }
        }
    }
    submitAction({action, betAmount});
}

template<typename NumT>
void Game<NumT>::toAct() {
    const auto info = currentDecision();
    int betAmount = 0;
    ACTION action = players[active]->makeAction(info, betAmount);
    if (action == RAISE) {
        betAmount = std::min(betAmount, players[active]->getChips());
        if (!isHumanTurn() && betAmount <= info.chipsToCall) action = CALL;
    }
    submitAction({action, betAmount});
}
