#include "game.h"
#include "assistant.h"
#include "baselineRanges.h"
#include "cliText.h"
#include "pot_calculator.h"
#include "rangeModel.h"
#include "tableText.h"
#include <algorithm>
#include <array>
#include <climits>
#include <cstdint>
#include <thread>
#include <random>
#include <type_traits>

const std::string stateStr[] = {"preflop", "flop", "turn", "river", "end"};

namespace preflop = holdem::preflop;
namespace hrange = holdem::range;

namespace {

TableRules legacyRules(int initialChips) {
    TableRules rules;
    rules.initialChips = initialChips;
    return rules;
}

std::vector<SeatSpec> legacySeats(int playerCount, int initialChips,
                                  const std::string& humanName, int humanIndex) {
    std::vector<SeatSpec> seats;
    seats.reserve(static_cast<std::size_t>(playerCount));
    int botNumber = 1;
    for (int i = 0; i < playerCount; ++i) {
        if (i == humanIndex) {
            seats.push_back({humanName, initialChips, SeatKind::LocalHuman});
        } else {
            seats.push_back({"BP" + std::to_string(botNumber++),
                             initialChips, SeatKind::Bot});
        }
    }
    return seats;
}

template<typename NumT>
constexpr int maxSeatsForDeck() {
    return std::is_same_v<NumT, CARDNUM> ? 23 : 15;
}

std::uint64_t randomSeed() {
    std::random_device device;
    return (static_cast<std::uint64_t>(device()) << 32) ^ device();
}

// splitmix64：由模拟下标派生独立随机流，使 calcRangeEquity 的结果与线程数
// 无关（Phase 5.2 确定性）。
std::uint64_t splitmix64(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

} // namespace

template<typename NumT>
void Game<NumT>::init_game() {
    chips = new int*[playerNum]();
    for (int i = 0; i < playerNum; i++)
        chips[i] = new int[4]{0};

    ftag = new bool[playerNum]();
    ctag = new bool[playerNum]();
    atag = new bool[playerNum]();
    raiseRights = new bool[playerNum]();
    for (int i = 0; i < playerNum; i++)
        raiseRights[i] = true;
    lastFullRaiseSize = rules_.bigBlind;

    active = playerNum == 2 ? dealer : (dealer + 3) % playerNum;
}

template<typename NumT>
void Game<NumT>::reset_tags() {
    for (int i = 0; i < playerNum; i++) {
        for (int j = 0; j < 4; j++)
            chips[i][j] = 0;
        ftag[i] = false;
        ctag[i] = false;
        atag[i] = false;
        raiseRights[i] = true;
    }
    lastFullRaiseSize = rules_.bigBlind;
    raiseCount = 0;
}

template<typename NumT>
void Game<NumT>::init_players(const std::vector<SeatSpec>& seats) {
    players.clear();
    seatKinds_.clear();
    players.reserve(seats.size());
    seatKinds_.reserve(seats.size());
    for (const SeatSpec& seat : seats) {
        switch (seat.kind) {
        case SeatKind::LocalHuman:
            players.push_back(std::make_unique<HumanPlayer<NumT>>(seat.name, seat.chips));
            break;
        case SeatKind::RemoteHuman:
            players.push_back(std::make_unique<RemotePlayer<NumT>>(seat.name, seat.chips));
            break;
        case SeatKind::Bot:
        default:
            players.push_back(std::make_unique<BotPlayer<NumT>>(
                seat.name, seat.chips, rng_));
            break;
        }
        seatKinds_.push_back(seat.kind);
    }
}

template<typename NumT>
void Game<NumT>::init_blinds() {
    handActions_.clear();
    preflopAggressor_ = -1;
    const int sb = pos.find(" S B ");
    const int bb = pos.find(" B B ");
    const auto postBlind = [&](int seat, int blind) {
        const int available = players[seat]->getChips();
        const int paid = std::min(available, blind);
        chips[seat][0] = paid;
        players[seat]->setChips(available - paid);
        if (players[seat]->getChips() == 0) {
            atag[seat] = true;
        }
    };
    postBlind(sb, rules_.smallBlind);
    postBlind(bb, rules_.bigBlind);
    lastBet = bb;
    lastFullRaiseSize = rules_.bigBlind;
    for (int i = 0; i < playerNum; i++)
        raiseRights[i] = true;
    commit[0] = std::max(chips[sb][0], chips[bb][0]);
    commit[1] = 0;
    commit[2] = 0;
    commit[3] = 0;

    // 盲注直接耗尽筹码的座位已经 all-in，不能成为行动者；
    // 若所有座位都无法行动，直接进入结算（公共牌在 settleRound 前揭示）。
    // 单挑时按钮兼小盲，翻前由按钮先行动；其余人数从 dealer+3 开始。
    active = playerNum == 2 ? dealer : (dealer + 3) % playerNum;
    int skipped = 0;
    while (skipped < playerNum
           && (ftag[active] || atag[active])) {
        active = (active + 1) % playerNum;
        ++skipped;
    }
    if (skipped >= playerNum) {
        stateCode = 4;
    }
}

template<typename NumT>
void Game<NumT>::checkState() {
    int i, n1 = 0, n2 = 0, n0 = 0;
    for (i = 0; i < playerNum; i++)
    {
        if (!ftag[i]) n0++;
        if (!ftag[i] && !atag[i]) n1++;    // 还在牌局中的玩家数
        if (!ftag[i] && !atag[i] && !ctag[i]) n2++;  // 还在牌局中且没有check的玩家数
    }
    if (n1 < 1 || n0 <= 1) { stateCode = 4; deck_.setShow(stateCode); return; }   // 当没有玩家时，游戏结束
    if (n1 == 1 && n2 == 0) { stateCode = 4; deck_.setShow(stateCode); return; }   // 当只剩下一个非Allin玩家且非fold玩家，且check状态时，游戏结束
    if (n1 > 1 && n2 == 0) {   // 当只剩多个非Allin玩家且非fold玩家，且全部check状态时，进入下一阶段
        stateCode++;
        raiseCount = 0;
        lastFullRaiseSize = rules_.bigBlind;
        for (int j = 0; j < playerNum; j++)
            if (!ftag[j] && !atag[j]) raiseRights[j] = true;
        deck_.setShow(stateCode);
        lastBet = -1;   // 清空lasetBet指针
        for (int j = 0; j < playerNum; j++) // 清空check tags
            if (!ftag[j])
                ctag[j] = false;
        // 移动active指针到庄位后一位
        active = dealer;
    }
    step();
}


template<typename NumT>
// Keep template implementation groups in this translation unit so the final
// explicit instantiations see every Game method definition.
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

        // 重放 handActions_ 构建范围模型：翻前映射为加权范围（识别全下），
        // 翻后按牌力/听牌加权收窄。
        hrange::RangeModel model(playerNum, depth);
        {
            std::vector<int> handStartStack(
                static_cast<std::size_t>(playerNum));
            for (int i = 0; i < playerNum; ++i) {
                handStartStack[static_cast<std::size_t>(i)] =
                    players[i]->getChips() + getPlayerCommited(i);
            }
            std::vector<int> paid(static_cast<std::size_t>(playerNum), 0);
            int runningPot = 0;
            const int sbSeat = pos.find(" S B ");
            const int bbSeat = pos.find(" B B ");
            if (sbSeat >= 0 && sbSeat < playerNum) {
                paid[static_cast<std::size_t>(sbSeat)] = std::min(
                    handStartStack[static_cast<std::size_t>(sbSeat)],
                    rules_.smallBlind);
                runningPot += paid[static_cast<std::size_t>(sbSeat)];
            }
            if (bbSeat >= 0 && bbSeat < playerNum) {
                paid[static_cast<std::size_t>(bbSeat)] = std::min(
                    handStartStack[static_cast<std::size_t>(bbSeat)],
                    rules_.bigBlind);
                runningPot += paid[static_cast<std::size_t>(bbSeat)];
            }

            int raises = 0;
            int lastRaiser = -1;
            for (const actInfo& action : handActions_) {
                if (action.id < 0 || action.id >= playerNum) continue;
                const std::size_t seat = static_cast<std::size_t>(action.id);
                if (action.act != FOLD) {
                    paid[seat] += action.betAmount;
                    runningPot += action.betAmount;
                }
                const bool allIn = handStartStack[seat] > 0
                    && paid[seat] >= handStartStack[seat];

                if (action.stateCode == 0) {
                    if (action.act == FOLD) continue;
                    hrange::PreflopActionView view;
                    view.seat = action.id;
                    view.act = action.act;
                    view.betAmount = action.betAmount;
                    view.allIn = allIn;
                    view.raisesBefore = raises;
                    view.behind = preflopSeatBehind(action.id);
                    view.raiserBehind = lastRaiser >= 0
                        ? preflopSeatBehind(lastRaiser) : -1;
                    view.inPositionVsRaiser = lastRaiser >= 0
                        && seatInPositionVs(action.id, lastRaiser);
                    model.applyPreflop(view);
                    if (action.act == RAISE) {
                        ++raises;
                        lastRaiser = action.id;
                    }
                } else if (action.stateCode >= 1 && action.act != FOLD) {
                    // 行动时刻的牌面：前 (street+2) 张公共牌。
                    const int street = action.stateCode;
                    int boardCount = street + 2;
                    if (boardCount > static_cast<int>(knownPub.size())) {
                        boardCount = static_cast<int>(knownPub.size());
                    }
                    std::array<int, 5> boardRanks{};
                    std::array<int, 5> boardSuits{};
                    int boardHighRank = -1;
                    for (int i = 0; i < boardCount; ++i) {
                        const std::size_t ci =
                            static_cast<std::size_t>(i);
                        boardRanks[static_cast<std::size_t>(i)] =
                            static_cast<int>(knownPub[ci].getNum());
                        boardSuits[static_cast<std::size_t>(i)] =
                            static_cast<int>(knownPub[ci].getSuit());
                        boardHighRank = std::max(
                            boardHighRank,
                            boardRanks[static_cast<std::size_t>(i)]);
                    }
                    const int potBefore = runningPot - action.betAmount;
                    hrange::PostflopActionView view;
                    view.seat = action.id;
                    view.street = street;
                    view.act = action.act;
                    view.betAmount = action.betAmount;
                    view.allIn = allIn;
                    view.raiseCountBefore = 0;
                    view.betFraction = (potBefore + action.betAmount) > 0
                        ? static_cast<double>(action.betAmount)
                            / static_cast<double>(potBefore + action.betAmount)
                        : 0.0;
                    model.applyPostflop(view, boardRanks.data(),
                                        boardSuits.data(), boardCount,
                                        boardHighRank);
                }
            }
        }

        // 收集未弃牌对手及其加权组合（前缀和用于加权采样）。
        std::vector<int> activeOpps;
        std::vector<const hrange::WeightedCombos*> oppCombos;
        std::vector<std::vector<float>> oppPrefix;
        activeOpps.reserve(static_cast<std::size_t>(playerNum));
        for (int seat = 0; seat < playerNum; ++seat) {
            if (seat == pi || ftag[seat]) continue;
            activeOpps.push_back(seat);
            const auto& wc = model.combosFor(seat);
            oppCombos.push_back(&wc);
            std::vector<float> prefix;
            prefix.reserve(wc.combos.size() + 1);
            prefix.push_back(0.0f);
            for (float w : wc.weights) {
                prefix.push_back(prefix.back() + w);
            }
            oppPrefix.push_back(std::move(prefix));
        }
        if (activeOpps.empty()) return 100.0;

        int numThreads = std::thread::hardware_concurrency();
        if (numThreads == 0) numThreads = 4;
        if (numThreads > simulations) numThreads = simulations;
        if (numThreads <= 0) numThreads = 1;
        const int perThread = simulations / numThreads;

        // 确定性：baseSeed 仅从 rng_ 抽取一次，每个模拟按下标派生独立随机流
        // （splitmix64），结果不随线程数变化。
        const std::uint64_t baseSeed = rng_();

        // 按模拟下标记录胜率：固定求和顺序，结果与线程划分完全无关。
        std::vector<double> simWin(static_cast<std::size_t>(simulations), 0.0);
        std::vector<std::thread> threads;
        for (int t = 0; t < numThreads; ++t) {
            threads.emplace_back([&, t]() {
                std::mt19937_64 rng(baseSeed); // 下方按模拟重播种
                const int start = t * perThread;
                const int end = (t == numThreads - 1)
                    ? simulations : start + perThread;
                const int oppCount = static_cast<int>(activeOpps.size());
                std::array<bool, 52> used{};
                std::array<int, 52> remaining{};
                std::array<std::pair<int, int>, 32> picked{};

                // 加权采样：按权重在 prefix 和上前缀二分抽取组合下标。
                auto sampleIndex = [&](const std::vector<float>& prefix) {
                    const float total = prefix.back();
                    if (total <= 0.0f || prefix.size() < 2) {
                        return static_cast<std::size_t>(0);
                    }
                    std::uniform_real_distribution<float> dist(0.0f, total);
                    const float r = dist(rng);
                    auto it = std::upper_bound(prefix.begin(), prefix.end(), r);
                    std::size_t idx =
                        static_cast<std::size_t>(it - prefix.begin()) - 1;
                    if (idx + 1 >= prefix.size()) {
                        idx = prefix.size() - 2;
                    }
                    return idx;
                };

                for (int sim = start; sim < end; ++sim) {
                    // 每个模拟的随机流仅由 (baseSeed, sim) 决定，与线程划分无关。
                    rng.seed(splitmix64(
                        baseSeed ^ static_cast<std::uint64_t>(sim)));
                    bool sampled = false;
                    for (int attempt = 0; attempt < 48 && !sampled; ++attempt) {
                        used = baseUsed;
                        bool conflict = false;
                        for (int k = 0; k < oppCount; ++k) {
                            const auto& wc =
                                *oppCombos[static_cast<std::size_t>(k)];
                            if (wc.combos.empty()) {
                                conflict = true;
                                break;
                            }
                            const std::size_t idx = sampleIndex(
                                oppPrefix[static_cast<std::size_t>(k)]);
                            const auto pick = wc.combos[idx];
                            if (used[static_cast<std::size_t>(pick.a)]
                                || used[static_cast<std::size_t>(pick.b)]) {
                                conflict = true;
                                break;
                            }
                            used[static_cast<std::size_t>(pick.a)] = true;
                            used[static_cast<std::size_t>(pick.b)] = true;
                            picked[static_cast<std::size_t>(k)] = {pick.a, pick.b};
                        }
                        if (!conflict) sampled = true;
                    }
                    if (!sampled) {
                        // 极窄范围互相阻塞时，按顺序取第一个合法组合兜底。
                        used = baseUsed;
                        for (int k = 0; k < oppCount; ++k) {
                            const auto& wc =
                                *oppCombos[static_cast<std::size_t>(k)];
                            bool found = false;
                            if (!wc.combos.empty()) {
                                std::uniform_int_distribution<std::size_t> dist(
                                    0, wc.combos.size() - 1);
                                const std::size_t offset = dist(rng);
                                for (std::size_t n = 0; n < wc.combos.size(); ++n) {
                                    const auto& pick =
                                        wc.combos[(offset + n) % wc.combos.size()];
                                    if (!used[static_cast<std::size_t>(pick.a)]
                                        && !used[static_cast<std::size_t>(pick.b)]) {
                                        used[static_cast<std::size_t>(pick.a)] = true;
                                        used[static_cast<std::size_t>(pick.b)] = true;
                                        picked[static_cast<std::size_t>(k)] = {pick.a, pick.b};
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
                            simWin[static_cast<std::size_t>(sim)] += share;
                        }
                    }
                }
            });
        }
        for (auto& thread : threads) thread.join();
        double win = 0.0;
        for (double value : simWin) win += value;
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

template<typename NumT>
std::vector<int> Game<NumT>::getWinners(const std::vector<int>& eligiblePlayers) const {
    int bestRank = INT_MAX;
    std::vector<int> winners;

    for (int idx : eligiblePlayers) {
        if (!ftag[idx]) {
            auto handCards = getFinalHands(idx);
            int rank = advancedEvaluate(handCards);
            if (rank < bestRank) {
                winners.clear();
                bestRank = rank;
                winners.push_back(idx);
            } else if (rank == bestRank) {
                winners.push_back(idx);
            }
        }
    }
    return winners;
}

template<typename NumT>
std::vector<SidePot> Game<NumT>::calculateSidePots() const {
    std::vector<int> contributions(static_cast<size_t>(playerNum));
    std::vector<bool> folded(static_cast<size_t>(playerNum));
    for (int i = 0; i < playerNum; i++) {
        contributions[static_cast<size_t>(i)] = getPlayerCommited(i);
        folded[static_cast<size_t>(i)] = ftag[i];
    }
    return holdem::calculatePots(contributions, folded).pots;
}

template<typename NumT>
Game<NumT>::Game(const Position& p, const int& c,
                 const HumanPlayer<NumT>& hp, const int& hppi)
    : Game(legacyRules(c),
           legacySeats(p.getPlayerNum(), c, hp.getName(), hppi),
           p.getDealer(), randomSeed(), hppi) {}

template<typename NumT>
Game<NumT>::Game(const TableRules& rules, std::vector<SeatSpec> seats,
                 int dealerIndex, std::uint64_t seed, int localViewSeat)
    : playerNum(static_cast<int>(seats.size())),
      inic(rules.initialChips),
      localViewSeat_(localViewSeat),
      dealer(dealerIndex),
      stateCode(0),
      pos(static_cast<int>(seats.size()), dealerIndex),
      rules_(rules),
      rng_(seed),
      raiseCount(0) {
    if (playerNum < 2) {
        throw Error(102, "System Error: at least two seats are required");
    }
    if (playerNum > maxSeatsForDeck<NumT>()) {
        throw Error(102, "System Error: too many seats for this deck");
    }
    if (dealer < 0 || dealer >= playerNum) {
        throw Error(102, "System Error: dealer index is out of range");
    }
    if (localViewSeat_ < -1 || localViewSeat_ >= playerNum) {
        throw Error(102, "System Error: view seat is out of range");
    }
    if (rules_.initialChips < rules_.bigBlind) {
        throw Error(102, "System Error: initial chips must cover the big blind");
    }

    try {
        init_game();
        init_players(seats);
        init_blinds();
        deck_.shuffle(rng_);
        deck_.deal(playerNum, hands);
        if (isEnd()) deck_.setShow(stateCode);
        if (localViewSeat_ >= 0) {
            hands[localViewSeat_][0].show = 1;
            hands[localViewSeat_][1].show = 1;
        }
        if constexpr (std::is_same_v<NumT, CARDNUM>) {
            if (!ensureAdvancedRanker<NumT>("resources/card5_dic_zipped.bin"))
                throw Error(101, "System Error: failed to load standard ranker data");
        } else if constexpr (std::is_same_v<NumT, SHORT_CARDNUM>) {
            if (!ensureAdvancedRanker<NumT>("resources/card5_dic_zipped_shortdeck.bin"))
                throw Error(101, "System Error: failed to load short-deck ranker data");
        }
    } catch (...) {
        // 构造函数抛出时析构函数不会运行，手动回收 RAII 之外的原生数组。
        releaseArrays();
        throw;
    }
}

template<typename NumT>
void Game<NumT>::releaseArrays() {
    if (chips != nullptr) {
        for (int i = 0; i < playerNum; i++) {
            delete[] chips[i];
        }
        delete[] chips;
        chips = nullptr;
    }
    delete[] ftag;
    ftag = nullptr;
    delete[] ctag;
    ctag = nullptr;
    delete[] atag;
    atag = nullptr;
    delete[] raiseRights;
    raiseRights = nullptr;
}

template<typename NumT>
Game<NumT>::~Game() {
    releaseArrays();
}


// Included by game.cpp so template definitions share explicit instantiation.

template<typename NumT>
void Game<NumT>::show(std::ostream& out) const {
    out << "================================================================" << std::endl;
    out << holdem::cli::tr("  Public: ", "  公共牌：") << std::endl;
    out << "			";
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
            << holdem::cli::tr(" chips:	", " 筹码:	");
        for (int j = 0; j < 2; j++)
            out << hands[i][j].toString() << ' ';
        out << "	" << getPlayerCommited(i);
        const std::string hand = holdem::handTypeDisplayText(
            HandType<NumT>::evaluate(getHands(i)).displayData());
        if (ftag[i])
            out << holdem::cli::tr("	(fold)	", "	已弃牌	") << hand;
        else
            out << "	" << std::fixed << std::setprecision(2)
                << win_rate[i] << "%	" << hand;
        out << std::endl;
    }
    out << "================================================================" << std::endl;
}

template<typename NumT>
void Game<NumT>::showPlayerView(std::ostream& out) const {
    // 单机 CLI 与在线 CLI 共用同一套按座位脱敏的文本排版。
    holdem::printTableSnapshot(out, snapshotForSeat(localViewSeat_));
}

template<typename NumT>
int Game<NumT>::getPot() const {
    int temp = 0;
    for (int i = 0; i < playerNum; i++)
        for (int j = 0; j < 4; j++)
            temp += chips[i][j];
    return temp;
}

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

    // preflopCallers：最后一次翻前加注之后、用筹码跟注（betAmount>0）的人数，
    // 供 3bet/squeeze 尺度参考。无加注（纯 limp 池）时恒为 0。
    {
        int raises = 0;
        int callersAfterLastRaise = 0;
        for (const actInfo& action : handActions_) {
            if (action.stateCode != 0) continue;
            if (action.act == RAISE) {
                ++raises;
                callersAfterLastRaise = 0; // 新加注重置跟注计数
            } else if (action.act == CALL && action.betAmount > 0
                && raises > 0) {
                ++callersAfterLastRaise;
            }
        }
        info.preflopCallers = (raises > 0) ? callersAfterLastRaise : 0;
    }
    info.opponentProfile = opponentProfile_;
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

template class Game<CARDNUM>;
template class Game<SHORT_CARDNUM>;
