#include "game.h"
#include "assistant.h"
#include "baselineRanges.h"
#include "cliText.h"
#include "pot_calculator.h"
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
#include "game/equity.inc"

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


#include "game/presentation.inc"

template<typename NumT>
int Game<NumT>::getPot() const {
    int temp = 0;
    for (int i = 0; i < playerNum; i++)
        for (int j = 0; j < 4; j++)
            temp += chips[i][j];
    return temp;
}

#include "game/actions.inc"

#include "game/round_lifecycle.inc"

template class Game<CARDNUM>;
template class Game<SHORT_CARDNUM>;
