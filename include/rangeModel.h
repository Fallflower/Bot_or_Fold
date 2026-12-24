#ifndef HOLDEM_RANGE_MODEL_H
#define HOLDEM_RANGE_MODEL_H

#include "baselineRanges.h"
#include "holdemPostflop.h"
#include <vector>

// 范围模型：把翻前行动映射为加权起手范围（识别 all-in），再用翻后行动按
// 牌力/听牌加权收窄，供 Game::calcRangeEquity 采样对手组合。
// 仅在单次 calcRangeEquity 调用内构建/销毁，不持有跨手牌状态。
namespace holdem {
namespace range {

using preflop::HandMask;

// 一副两牌组合（牌 id = rank*4 + suit, 0..51）。
struct Combo {
    int a;
    int b;
};

// 某个座位的加权组合列表（权重 0 表示排除）。
struct WeightedCombos {
    std::vector<Combo> combos;
    std::vector<float> weights;  // 与 combos 平行
    float totalWeight() const {
        float sum = 0.0f;
        for (float w : weights) sum += w;
        return sum;
    }
    bool empty() const { return combos.empty(); }
};

// 单个翻前行动视图（由重放 handActions_ 生成）。
struct PreflopActionView {
    int seat = -1;
    int act = 0;              // ACTION
    int betAmount = 0;        // 本次动作支付的筹码
    bool allIn = false;       // 该玩家此动作后是否全下
    int raisesBefore = 0;     // 此动作前的翻前加注次数
    int behind = 0;           // 静态翻前位置：身后座位数
    int raiserBehind = -1;    // 最后加注者的 playersBehind（-1 = 无）
    bool inPositionVsRaiser = false;
};

// 单个翻后行动视图。
struct PostflopActionView {
    int seat = -1;
    int street = 0;           // 1..3
    int act = 0;              // ACTION
    int betAmount = 0;
    bool allIn = false;
    int raiseCountBefore = 0; // 此动作前本街加注次数
    double betFraction = 0.0; // betAmount / (potBefore + betAmount)，判断超大额
};

class RangeModel {
public:
    RangeModel(int playerNum, int depthBucket);

    // 应用一个翻前行动（按顺序调用）。
    void applyPreflop(const PreflopActionView& view);

    // 应用一个翻后行动。boardRanks/boardSuits 为该行动时刻的牌面（长度
    // boardCount）；boardHighRank 为牌面最高秩（无牌面传 -1）。
    void applyPostflop(const PostflopActionView& view,
                       const int* boardRanks, const int* boardSuits,
                       int boardCount, int boardHighRank);

    // 某座位的加权组合（惰性构建，应用完所有行动后调用）。范围为空时回退到
    // 全部组合，保证采样不会失败。
    const WeightedCombos& combosFor(int seat);

    // 全部 1326 组合（所有范围collapse时的兜底）。
    static const std::vector<Combo>& allCombos();

private:
    int playerNum_;
    int depthBucket_;
    std::vector<HandMask> preflopMask_;          // 每座位翻前范围（0/1）
    std::vector<std::vector<float>> comboWeight_; // 每座位 1326 维权重，-1 = 未展开
    std::vector<WeightedCombos> combos_;
    std::vector<bool> combosBuilt_;
};

} // namespace range
} // namespace holdem

#endif