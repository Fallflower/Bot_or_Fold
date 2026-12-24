// Included by game.cpp so template definitions share explicit instantiation.

const std::vector<Card<NumT>> Game<NumT>::getHands(const int& k) const {
    std::vector<Card<NumT>> temp;
    int sc = stateCode > 3 ? 3 : stateCode;
    if (sc) {
        const auto& pub = deck_.getPubCards();
        temp.assign(pub.begin(), pub.end() - 3 + sc);
    }
    temp.insert(temp.end(), hands[k].begin(), hands[k].end());
    return temp;
}

template<typename NumT>
const std::vector<Card<NumT>> Game<NumT>::getFinalHands(const int& k) const {
    std::vector<Card<NumT>> temp;
    const auto& pub = deck_.getPubCards();
    temp.assign(pub.begin(), pub.end());
    temp.insert(temp.end(), hands[k].begin(), hands[k].end());
    return temp;
}

template<typename NumT>
double Game<NumT>::calcEquity(const int& pi, const int& simulations) const {
    if constexpr (std::is_same_v<NumT, CARDNUM>) {
        return calcRangeEquity(pi, simulations);
    }
    std::vector<Card<NumT>> knownPubCards = getKnownPubCards();
    int left_n = 5 - static_cast<int>(knownPubCards.size());
    Deck<NumT> simDeck(getHands(pi));   // 构造一个模拟牌堆，不含玩家pi的手牌和已知的公共牌

    // 线程数取自 hardware_concurrency：同一进程/硬件下固定 seed 可复现；
    // 跨机器复盘需要显式固定线程数（后续接入回放时处理）。
    int num_threads = std::thread::hardware_concurrency();
    if (num_threads == 0) num_threads = 4;  // fallback on platforms where it returns 0 (e.g. some Android NDK)
    if (num_threads > simulations) num_threads = simulations;
    if (num_threads <= 0) num_threads = 1;

    int per_thread = simulations / num_threads;

    // 在主线程一次性派生线程种子，保证相同牌局种子下模拟结果可复现。
    std::vector<std::uint64_t> threadSeeds(static_cast<std::size_t>(num_threads));
    for (std::uint64_t& seed : threadSeeds) seed = rng_();

    std::vector<std::vector<double>> local_win(num_threads, std::vector<double>(playerNum, 0.0));
    std::vector<std::thread> threads;

    for (int t = 0; t < num_threads; t++) {
        threads.emplace_back([&, t]() {
            std::mt19937 rng(static_cast<std::mt19937::result_type>(threadSeeds[t]));
            int start = t * per_thread;
            int end = (t == num_threads - 1) ? simulations : start + per_thread;

            for (int i = start; i < end; i++) {
                Deck<NumT> tempDeck = simDeck;  // 复制构造的牌堆
                tempDeck.shuffle(rng);
                std::vector<std::vector<Card<NumT>>> simHands;
                tempDeck.deal(playerNum - 1, simHands); // 发牌给除玩家pi之外的其他玩家(pn-1人)
                std::vector<Card<NumT>> pub_cards(knownPubCards.begin(), knownPubCards.end());
                if (left_n > 0) {   // 拼接已知的公共牌和随机发的公共牌
                    const auto remain_pub = tempDeck.getFrontN(left_n);
                    pub_cards.insert(pub_cards.end(), remain_pub.begin(), remain_pub.end());
                }
                simHands.insert(simHands.begin() + pi, hands[pi]); // 将玩家pi的手牌插入模拟手牌正确的位置
                auto winners = checkWinner(simHands, pub_cards);
                double share = 1.0 / winners.size();
                for (auto j : winners)
                    local_win[t][j] += share;
            }
        });
    }

    for (auto& t : threads) t.join();

    std::vector<double> win(playerNum, 0.0);
    for (int t = 0; t < num_threads; t++)
        for (int i = 0; i < playerNum; i++)
            win[i] += local_win[t][i];

    return win[pi] * 100.0 / simulations;
}

template<typename NumT>
int Game<NumT>::preflopSeatBehind(int seat) const {
    if (playerNum <= 1 || seat < 0 || seat >= playerNum) return 0;
    const int first = (playerNum == 2) ? dealer : (dealer + 3) % playerNum;
    const int distance = (seat - first + playerNum) % playerNum;
    return playerNum - 1 - distance;
}

template<typename NumT>
bool Game<NumT>::seatInPositionVs(int seat, int other) const {
    if (seat == other) return false;
    const int start = (dealer + 1) % playerNum;
    const int a = (seat - start + playerNum) % playerNum;
    const int b = (other - start + playerNum) % playerNum;
    return a > b;
}

template<typename NumT>
bool Game<NumT>::seatInPosition(int seat) const {
    const int start = (dealer + 1) % playerNum;
    const int myOrder = (seat - start + playerNum) % playerNum;
    for (int i = 0; i < playerNum; ++i) {
        if (i == seat || ftag[i]) continue;
        if (players[i]->getChips() <= 0) continue;
        const int order = (i - start + playerNum) % playerNum;
        if (order > myOrder) return false;
    }
    return true;
}

// 标准牌的范围加权胜率：按翻前行动重建每个未弃牌对手的起手范围，
// 在范围内按两牌组合均匀采样，再补全公共牌做蒙特卡洛模拟。
template<typename NumT>
double Game<NumT>::calcRangeEquity(const int& pi, const int& simulations) const {
    if constexpr (!std::is_same_v<NumT, CARDNUM>) {
        return 0.0;
    } else {
        if (simulations <= 0) return 0.0;

        const auto cardId = [](const Card<NumT>& card) {
            return static_cast<int>(card.getNum()) * 4
                + static_cast<int>(card.getSuit());
        };
        std::array<bool, 52> baseUsed{};
        if (pi >= 0 && pi < playerNum) {
            for (const Card<NumT>& card : hands[pi]) {
                baseUsed[static_cast<std::size_t>(cardId(card))] = true;
            }
        }
        const std::vector<Card<NumT>> knownPub = getKnownPubCards();
        for (const Card<NumT>& card : knownPub) {
            baseUsed[static_cast<std::size_t>(cardId(card))] = true;
        }
        std::vector<int> baseRemaining;
        baseRemaining.reserve(52);
        for (int id = 0; id < 52; ++id) {
            if (!baseUsed[static_cast<std::size_t>(id)]) {
                baseRemaining.push_back(id);
            }
        }
        const int leftN = 5 - static_cast<int>(knownPub.size());

        int minTotal = INT_MAX;
        for (int i = 0; i < playerNum; ++i) {
            if (ftag[i]) continue;
            minTotal = std::min(
                minTotal, players[i]->getChips() + getPlayerCommited(i));
        }
        const double effBB =
            (minTotal == INT_MAX || rules_.bigBlind <= 0)
            ? 100.0
            : static_cast<double>(minTotal) / rules_.bigBlind;
        const int depth = preflop::depthBucketFromEffectiveBB(effBB);

        // 从左到右重放翻前行动，更新每个行动者的起手范围。
        std::vector<preflop::HandMask> masks(
            static_cast<std::size_t>(playerNum), preflop::allHands());
        int raises = 0;
        int lastRaiser = -1;
        for (const actInfo& action : handActions_) {
            if (action.stateCode != 0) continue;
            if (action.id < 0 || action.id >= playerNum) continue;
            if (action.act == FOLD) continue;
            const int behind = preflopSeatBehind(action.id);
            if (action.act == RAISE) {
                if (raises == 0) {
                    masks[static_cast<std::size_t>(action.id)] =
                        behind <= 0 ? preflop::bbIsoRange(depth)
                                    : preflop::openRange(depth, behind);
                } else if (raises == 1) {
                    const int rb = lastRaiser >= 0
                        ? preflopSeatBehind(lastRaiser) : 4;
                    masks[static_cast<std::size_t>(action.id)] =
                        preflop::threeBetRange(depth, rb)
                        | preflop::threeBetMixedRange(depth, rb);
                } else if (raises == 2) {
                    masks[static_cast<std::size_t>(action.id)] =
                        preflop::fourBetRange(depth);
                } else {
                    masks[static_cast<std::size_t>(action.id)] =
                        preflop::fourBetShoveRange(depth);
                }
                ++raises;
                lastRaiser = action.id;
            } else if (action.act == CALL) {
                if (action.betAmount == 0) continue; // 大盲过牌不收缩范围
                const bool ip = lastRaiser >= 0
                    && seatInPositionVs(action.id, lastRaiser);
                if (raises == 0) {
                    masks[static_cast<std::size_t>(action.id)] =
                        preflop::limpRange(depth);
                } else if (raises == 1) {
                    const int rb = lastRaiser >= 0
                        ? preflopSeatBehind(lastRaiser) : 4;
                    masks[static_cast<std::size_t>(action.id)] =
                        preflop::callOpenRange(depth, behind, rb, ip);
                } else if (raises == 2) {
                    masks[static_cast<std::size_t>(action.id)] =
                        preflop::callThreeBetRange(depth, ip);
                } else {
                    masks[static_cast<std::size_t>(action.id)] =
                        preflop::callFourBetRange(depth, ip);
                }
            }
        }

        std::vector<int> activeOpps;
        std::vector<std::vector<std::pair<int, int>>> combos;
        activeOpps.reserve(static_cast<std::size_t>(playerNum));
        combos.reserve(static_cast<std::size_t>(playerNum));
        for (int seat = 0; seat < playerNum; ++seat) {
            if (seat == pi || ftag[seat]) continue;
            activeOpps.push_back(seat);
            std::vector<std::pair<int, int>> list;
            list.reserve(1326);
            for (int a = 0; a < 52; ++a) {
                const int rankA = a / 4;
                const int suitA = a % 4;
                for (int b = a + 1; b < 52; ++b) {
                    const int rankB = b / 4;
                    const int suitB = b % 4;
                    const int idx = preflop::handIndex(
                        rankA, rankB, suitA == suitB);
                    if (masks[static_cast<std::size_t>(seat)].test(
                            static_cast<std::size_t>(idx))) {
                        list.emplace_back(a, b);
                    }
                }
            }
            combos.push_back(std::move(list));
        }
        if (activeOpps.empty()) return 100.0;

        int numThreads = std::thread::hardware_concurrency();
        if (numThreads == 0) numThreads = 4;
        if (numThreads > simulations) numThreads = simulations;
        if (numThreads <= 0) numThreads = 1;
        const int perThread = simulations / numThreads;

        std::vector<std::uint64_t> threadSeeds(
            static_cast<std::size_t>(numThreads));
        for (std::uint64_t& seed : threadSeeds) seed = rng_();

        std::vector<double> localWin(static_cast<std::size_t>(numThreads), 0.0);
        std::vector<std::thread> threads;
        for (int t = 0; t < numThreads; ++t) {
            threads.emplace_back([&, t]() {
                std::mt19937 rng(
                    static_cast<std::mt19937::result_type>(threadSeeds[t]));
                const int start = t * perThread;
                const int end = (t == numThreads - 1)
                    ? simulations : start + perThread;
                const int oppCount = static_cast<int>(activeOpps.size());
                std::array<bool, 52> used{};
                std::array<int, 52> remaining{};
                std::array<std::pair<int, int>, 32> picked{};

                for (int sim = start; sim < end; ++sim) {
                    bool sampled = false;
                    for (int attempt = 0; attempt < 48 && !sampled; ++attempt) {
                        used = baseUsed;
                        bool conflict = false;
                        for (int k = 0; k < oppCount; ++k) {
                            const auto& list =
                                combos[static_cast<std::size_t>(k)];
                            if (list.empty()) {
                                conflict = true;
                                break;
                            }
                            std::uniform_int_distribution<std::size_t> dist(
                                0, list.size() - 1);
                            const auto pick = list[dist(rng)];
                            if (used[static_cast<std::size_t>(pick.first)]
                                || used[static_cast<std::size_t>(pick.second)]) {
                                conflict = true;
                                break;
                            }
                            used[static_cast<std::size_t>(pick.first)] = true;
                            used[static_cast<std::size_t>(pick.second)] = true;
                            picked[static_cast<std::size_t>(k)] = pick;
                        }
                        if (!conflict) sampled = true;
                    }
                    if (!sampled) {
                        // 极窄范围互相阻塞时，按顺序取第一个合法组合兜底。
                        used = baseUsed;
                        for (int k = 0; k < oppCount; ++k) {
                            const auto& list =
                                combos[static_cast<std::size_t>(k)];
                            bool found = false;
                            if (!list.empty()) {
                                std::uniform_int_distribution<std::size_t> dist(
                                    0, list.size() - 1);
                                const std::size_t offset = dist(rng);
                                for (std::size_t n = 0; n < list.size(); ++n) {
                                    const auto& pick =
                                        list[(offset + n) % list.size()];
                                    if (!used[static_cast<std::size_t>(pick.first)]
                                        && !used[static_cast<std::size_t>(pick.second)]) {
                                        used[static_cast<std::size_t>(pick.first)] = true;
                                        used[static_cast<std::size_t>(pick.second)] = true;
                                        picked[static_cast<std::size_t>(k)] = pick;
                                        found = true;
                                        break;
                                    }
                                }
                            }
                            if (!found) {
                                int ids[2] = {-1, -1};
                                for (int n = 0; n < 2; ++n) {
                                    std::uniform_int_distribution<int> dist(0, 51);
                                    for (int tries = 0; tries < 200; ++tries) {
                                        const int id = dist(rng);
                                        if (!used[static_cast<std::size_t>(id)]) {
                                            ids[n] = id;
                                            break;
                                        }
                                    }
                                    if (ids[n] < 0) {
                                        for (int id = 0; id < 52; ++id) {
                                            if (!used[static_cast<std::size_t>(id)]) {
                                                ids[n] = id;
                                                break;
                                            }
                                        }
                                    }
                                    if (ids[n] >= 0) {
                                        used[static_cast<std::size_t>(ids[n])] = true;
                                    }
                                }
                                picked[static_cast<std::size_t>(k)] =
                                    {ids[0], ids[1]};
                            }
                        }
                    }

                    int remCount = 0;
                    for (int id : baseRemaining) {
                        if (!used[static_cast<std::size_t>(id)]) {
                            remaining[static_cast<std::size_t>(remCount++)] = id;
                        }
                    }
                    for (int n = 0; n < leftN && n < remCount; ++n) {
                        std::uniform_int_distribution<int> dist(n, remCount - 1);
                        const int j = dist(rng);
                        std::swap(remaining[static_cast<std::size_t>(n)],
                                  remaining[static_cast<std::size_t>(j)]);
                    }
                    std::vector<Card<NumT>> pubCards = knownPub;
                    pubCards.reserve(5);
                    for (int n = 0; n < leftN && n < remCount; ++n) {
                        const int id = remaining[static_cast<std::size_t>(n)];
                        pubCards.push_back(Card<NumT>(
                            static_cast<NumT>(id / 4),
                            static_cast<SUIT>(id % 4)));
                    }
                    std::vector<std::vector<Card<NumT>>> simHands(
                        static_cast<std::size_t>(playerNum));
                    if (pi >= 0 && pi < playerNum) simHands[pi] = hands[pi];
                    for (int k = 0; k < oppCount; ++k) {
                        const auto& pick = picked[static_cast<std::size_t>(k)];
                        const int seat = activeOpps[static_cast<std::size_t>(k)];
                        simHands[static_cast<std::size_t>(seat)] = {
                            Card<NumT>(static_cast<NumT>(pick.first / 4),
                                       static_cast<SUIT>(pick.first % 4)),
                            Card<NumT>(static_cast<NumT>(pick.second / 4),
                                       static_cast<SUIT>(pick.second % 4)),
                        };
                    }
                    const std::vector<int> winners =
                        checkWinner(simHands, pubCards);
                    const double share = winners.empty()
                        ? 0.0 : 1.0 / static_cast<double>(winners.size());
                    for (int winner : winners) {
                        if (winner == pi) {
                            localWin[static_cast<std::size_t>(t)] += share;
                        }
                    }
                }
            });
        }
        for (auto& thread : threads) thread.join();
        double win = 0.0;
        for (double value : localWin) win += value;
        return win * 100.0 / static_cast<double>(simulations);
    }
}

template<typename NumT>
std::vector<double> Game<NumT>::calcWinRate(const int& simulations) const {
    std::vector<double> win(playerNum, 0.0);
    if (stateCode < 3) {
        int known_pub_cards_num = (stateCode) ? stateCode + 2 : 0;
        std::vector<Card<NumT>> deck_remain = deck_.remainingDeck(playerNum, known_pub_cards_num);

        int num_threads = std::thread::hardware_concurrency();
        if (num_threads == 0) num_threads = 4;
        int per_thread = simulations / num_threads;

        std::vector<std::uint64_t> threadSeeds(static_cast<std::size_t>(num_threads));
        for (std::uint64_t& seed : threadSeeds) seed = rng_();

        std::vector<std::vector<double>> local_win(num_threads, std::vector<double>(playerNum, 0.0));
        std::vector<std::thread> threads;

        for (int t = 0; t < num_threads; t++) {
            threads.emplace_back([&, t]() {
                std::mt19937 engin(static_cast<std::mt19937::result_type>(threadSeeds[t]));
                int start = t * per_thread;
                int end = (t == num_threads - 1) ? simulations : start + per_thread;

                for (int i = start; i < end; i++) {
                    auto tmp = deck_remain;
                    std::shuffle(tmp.begin(), tmp.end(), engin);
                    std::vector<Card<NumT>> board(tmp.begin(), tmp.begin() + 5 - known_pub_cards_num);
                    const auto& pub = deck_.getPubCards();
                    board.insert(board.end(), pub.begin(), pub.begin() + known_pub_cards_num);
                    auto winners = checkWinner(hands, board);
                    double share = 1.0 / winners.size();
                    for (auto j : winners)
                        local_win[t][j] += share;
                }
            });
        }

        for (auto& t : threads) t.join();

        for (int t = 0; t < num_threads; t++)
            for (int i = 0; i < playerNum; i++)
                win[i] += local_win[t][i];
    }

    if (stateCode >= 3) {
        auto winners = checkWinner(hands, deck_.getPubCards());
        int n = winners.size();
        if (n == 1) win[winners[0]] = 1.0 * simulations;
    }

    for (int i = 0; i < playerNum; i++)
        win[i] = 100.0 * win[i] / simulations;
    return win;
}

template<typename NumT>
std::vector<int> Game<NumT>::checkWinner(const std::vector<std::vector<Card<NumT>>>& simHands, const std::vector<Card<NumT>>& publicCards) const {
    if (static_cast<int>(simHands.size()) != playerNum) throw Error(3, "System Error: simHands size mismatch");
    std::vector<int> res;
    int bestRank = INT_MAX;     // rank越小牌型越大
    for (int i = 0; i < playerNum; i++) {
        if (!ftag[i]) {         // 排除fold玩家
            std::vector<Card<NumT>> handCards = simHands[i];
            handCards.insert(handCards.end(), publicCards.begin(), publicCards.end());
            int rank = advancedEvaluate(handCards);
            if (rank == INT_MAX) throw Error(4, "System Error: look up table failed");
            if (rank < bestRank) {
                res.clear();
                bestRank = rank;
                res.push_back(i);
            } else if (rank == bestRank) {
                res.push_back(i);
            }
        }
    }
    return res;
}
