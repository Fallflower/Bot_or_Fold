#ifndef __PLAYER_H__
#define __PLAYER_H__

#include "card.h"
#include "handType.h"
#include <stdexcept>
#include <vector>

enum ACTION {
	FOLD,
	CALL,
	RAISE
};

inline std::string action2str(const ACTION& action) {
    static const std::string actionStr[] = {"Fold", "Call", "Raise"};
    return actionStr[action];
}

struct actInfo {
	int id;
	int stateCode;
	ACTION act;
	int betAmount;

	actInfo() : id(-1), stateCode(-1), act(CALL), betAmount(0) {}
	actInfo(int id, int stateCode, ACTION act, int betAmount) : id(id), stateCode(stateCode), act(act), betAmount(betAmount) {}
	std::ostream &output(std::ostream &out) const;
};

inline std::ostream &operator<<(std::ostream &out, const actInfo& t) {
	t.output(out);
	return out;
}

// 对手统计画像（Phase 6 / P2-2）：由服务端/session 在两手之间累计并注入。
// 全部字段默认中性（0 = 无信息），Bot 据此只做有限的三项调整；中性时行为
// 与基线完全一致，保证回归安全。跨手持久化与协议扩展不在本阶段范围。
struct OpponentProfile {
    double vpip = 0.0;        // 主动入池率（0-1）
    double pfr = 0.0;         // 翻前加注率（0-1）
    double aggression = 0.0;  // 侵略性程度（0-1，越高越激进）
    double foldToCbet = 0.0;  // 面对 c-bet 的弃牌率（0-1）
};

template<typename NumT = CARDNUM>
struct gameInfo {
	int playerNum;	   	 // 玩家数量
	int remainPlayerNum; // 剩余玩家数
    int stateCode;       // 轮次: 0=preflop, 1=flop, 2=turn, 3=river
    int pot;             // 底池总筹码
    int chipsToCall;     // 需要跟注的金额
    int playerCommited;  // 当前玩家本轮已投入筹码
	double winRate;      // 当前玩家胜率（百分数）
	std::string positionStr;  // 当前玩家位置
    std::vector<Card<NumT>> handCards;  // 当前玩家的手牌
    std::vector<Card<NumT>> publicCards; // 已发公共牌
    HandType<NumT> handType;  // 当前玩家的牌型
    std::vector<ACTION> legalActions;  // 合法操作列表
    int raiseCount;                      // 当前街的加注次数

    // —— 基线策略（BotPlayer）需要的扩展上下文 ——
    int minRaise = 0;                  // 最小合法加注额（本次投入筹码）
    int maxRaise = 0;                  // 最大合法加注额（剩余筹码）
    int currentBet = 0;                // 当前街最高投入（commit[stateCode]）
    int committedThisStreet = 0;       // 自己当前街已投入筹码
    int limpers = 0;                   // 翻前已平跟/补齐入池的人数
    int nonFoldedPlayers = 0;          // 含自己在内的未弃牌人数
    int playersBehind = 0;             // 静态翻前位置：身后座位数（BTN=2, SB=1, BB=0）
    int effectiveStack = 0;            // 未弃牌玩家中最小的剩余筹码
    double effectiveStackBB = 0.0;     // 手牌起始有效筹码 / 大盲
    double spr = 0.0;                  // 有效剩余筹码 / 当前底池
    bool inPosition = false;           // 翻后是否相对未弃牌对手最后行动
    bool isPreflopAggressor = false;   // 自己是否为最后翻前加注者
    int preflopAggressorBehind = -1;   // 最后翻前加注者的 playersBehind
    bool facingAllIn = false;          // 当前面对的最后下注/加注来自 all-in 玩家
    int preflopCallers = 0;            // 翻前最后一次加注之后、投入筹码跟注的人数（用于 3bet 尺度）
    int bigBlind = 2;
    int smallBlind = 1;
    OpponentProfile opponentProfile;   // 对手统计画像（Phase 6，默认中性，不改变决策）
};

template<typename NumT = CARDNUM>
class Player {
	template<typename> friend class Game;
protected:
    std::string name;
    std::vector<actInfo> actionHistory;
    int chips;

	void decChips(const int& amount) {chips -= amount;}
	void addChips(const int& amount) {chips += amount;}
	void setChips(const int& amount) {chips = amount; }
	virtual ACTION makeAction(const gameInfo<NumT>&, int &) = 0;

	void addActionHistory(const actInfo& act) { actionHistory.push_back(act); }
public:
	Player(const std::string &name, int startingChips): name{name}, chips{startingChips} {}
	virtual ~Player() = default;

	void setName(const std::string &newName) { name = newName; }
	int getChips() const { return chips; }
	actInfo getLastAction() const {
		if (actionHistory.size() > 0) return actionHistory.back();
		return actInfo();
	}
	std::string getName() const { return name; }
};

// 远程真人座位：行动必须由服务端通过网络接收后调用 submitActionForSeat，
// 不允许引擎内部通过 makeAction 直接驱动。
template<typename NumT = CARDNUM>
class RemotePlayer : public Player<NumT> {
public:
	RemotePlayer(const std::string &name, int startingChips)
		: Player<NumT>(name, startingChips) {}

	ACTION makeAction(const gameInfo<NumT>&, int &) override {
		throw std::logic_error(
			"Remote player action must be submitted through the game API.");
	}
};


#endif
