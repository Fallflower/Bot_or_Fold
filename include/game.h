#ifndef __GAME_H__
#define __GAME_H__
#include "handType.h"
#include "handType_.h"
#include "deck.h"
#include "position.h"
#include "humanPlayer.h"
#include "botPlayer.h"
#include "gameLog.h"
#include "gameState.h"
#include "gameConfig.h"
#include <cstdint>
#include <memory>
#include <random>
#include <iostream>

extern const std::string stateStr[];

template<typename NumT = CARDNUM>
class Game
{
private:
    std::vector<std::vector<Card<NumT>>> hands;
    Deck<NumT> deck_;

    int playerNum;
    std::vector<std::unique_ptr<Player<NumT>>> players;
    std::vector<SeatKind> seatKinds_;
    int inic;            // initial chips
    int localViewSeat_;  // 本地视图座位；-1 表示无本地座位（服务端）
    int dealer;
    int stateCode;  // 0, 1, 2, 3, 4
    int commit[4];  // Chips commitment of each round (2 means big blind)
    Position pos;
    TableRules rules_;
    // 牌局自己的随机源；calcEquity/calcWinRate 为 const，但需要派生线程种子。
    mutable std::mt19937_64 rng_;

    int active;     // index: active player
    int lastBet;    // index: the last player who bet
    int **chips = nullptr; // [playerNum, 4] chips commitment of each player at each round
    bool *ftag = nullptr;  // fold tags
    bool *ctag = nullptr;  // check tags
    bool *atag = nullptr;  // all-in tags
    bool *raiseRights = nullptr; // 当前街每个座位是否仍有再加注权
    int lastFullRaiseSize; // 当前街最近一次完整加注幅度
    int raiseCount; // 当前轮的加注次数（0=none\blind, 1=open, 2=3-bet, ...)
    bool roundSettled = false;
    RoundResult roundResult_;
    // 本手按时间顺序记录的全部行动，用于按行动重建对手翻前范围。
    std::vector<actInfo> handActions_;
    int preflopAggressor_ = -1; // 最后翻前加注者座位；新一手重置为 -1
    OpponentProfile opponentProfile_; // 对手统计画像（Phase 6）；默认中性

    void init_game();
    void releaseArrays();
    void reset_tags();
    void init_players(const std::vector<SeatSpec>& seats);
    void init_blinds();
    void checkState();
    void applyAction(const ActionCommand& command);
    void fold();
    void call(const int&);
    void bet(const int&);

    int getPlayerCommited(const int& pi) const {
        int sum = 0;
        for (int i = 0; i < 4; i++) sum += chips[pi][i];
        return sum;
    }

    void step() {   // move "active"
        active = (active + 1) % playerNum;
        while (ftag[active] || atag[active]) active = (active + 1) % playerNum;
    }

    const std::vector<Card<NumT>> getHands(const int&) const;   // 3/4/5 + 2
    const std::vector<Card<NumT>> getFinalHands(const int&) const;  // 5 + 2
    const std::vector<Card<NumT>> getKnownPubCards() const {        // 3/4/5
        std::vector<Card<NumT>> temp;
        for (auto c:deck_.getPubCards())
            if (c.show) temp.push_back(c);
        return temp;
    }

    double calcEquity(const int&, const int& = 12288) const;  // 玩家视角胜率（标准牌按对手范围加权，短牌对随机对手）
    double calcRangeEquity(const int&, const int& simulations) const;  // 标准牌：按翻前行动范围采样对手的胜率
    std::vector<double> calcWinRate(const int& simulations = 12288) const;  // 返回上帝视角所有玩家胜率百分数
    int preflopSeatBehind(int seat) const;  // 静态翻前位置：身后座位数
    bool seatInPosition(int seat) const;    // 相对未弃牌且有筹码的对手是否最后行动
    bool seatInPositionVs(int seat, int other) const; // 相对指定对手是否后行动
    std::vector<int> checkWinner(const std::vector<std::vector<Card<NumT>>>& hands, const std::vector<Card<NumT>>& publicCards) const; // 判断特定输入的玩家手牌组合下的赢家
    std::vector<int> getWinners(const std::vector<int>& eligiblePlayers) const;  // 计算 eligiblePlayers 中的赢家
public:
    // 离线兼容构造：一个本地真人 + 其余 Bot。
    Game(const Position& posInfo, const int& initialChips, const HumanPlayer<NumT>& humanPlayer, const int &humanPlayerPosIndex);
    // 服务端/多真人构造：座位类型、规则、庄家与随机种子全部显式传入。
    Game(const TableRules& rules, std::vector<SeatSpec> seats,
         int dealerIndex, std::uint64_t seed, int localViewSeat = -1);
    ~Game();

    void show(std::ostream& out = std::cout) const;
    void showPlayerView(std::ostream& out = std::cout) const;
    int getPot() const;
    int getChipsToCall() const { return isEnd() ? 0 : commit[stateCode] - chips[active][stateCode]; }
    int getState() const { return stateCode; }

    int seatCount() const { return playerNum; }
    int activeSeat() const { return isEnd() ? -1 : active; }
    SeatKind seatKind(int seat) const;
    bool isBotTurn() const { return !isEnd() && seatKind(active) == SeatKind::Bot; }

    gameInfo<NumT> currentDecision() const;
    DecisionRequest decisionRequest() const;
    // 注入对手统计画像（Phase 6 / P2-2）：由服务端/session 在两手之间累计。
    // 不设置时保持中性，Bot 行为与基线一致。
    void setOpponentProfile(const OpponentProfile& profile) {
        opponentProfile_ = profile;
    }
    OpponentProfile opponentProfile() const { return opponentProfile_; }
    void submitAction(const ActionCommand& command);
    // 服务端入口：动作必须来自当前行动座位。
    void submitActionForSeat(int seat, const ActionCommand& command);
    void advanceBot();
    bool isHumanTurn() const {
        return !isEnd() && localViewSeat_ >= 0 && active == localViewSeat_;
    }
    // 按座位脱敏的视图；seat < 0 表示无本地座位的旁观/服务端视角。
    TableSnapshot snapshotForSeat(int seat) const;
    TableSnapshot snapshot() const;
    RoundResult settleRound();

    void toAct();
    void afterEnd();
    void nextRound();

    bool isEnd() const { return stateCode > 3; }
    Position getPosiInfo() const { return pos; }
    std::vector<SidePot> calculateSidePots() const;  // 计算所有边池（含主池）

};
#endif
