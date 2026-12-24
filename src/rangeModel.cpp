#include "rangeModel.h"
#include "player.h" // ACTION 枚举（FOLD/CALL/RAISE）

namespace holdem {
namespace range {

namespace {

// 翻后收窄系数 kNarrow[actionCat][bucket]。
// actionCat: 0=下注/加注(非超大额), 1=超大额/全下, 2=面对下注跟注, 3=过牌, 4=弃牌
// bucket:    0=空气, 1=中对, 2=听牌, 3=强成牌
constexpr float kNarrow[5][4] = {
    {0.15f, 0.75f, 1.0f, 1.0f},  // 下注/加注（非超大额）
    {0.03f, 0.25f, 0.5f, 1.0f},  // 超大额 / 全下
    {0.05f, 1.0f,  1.0f, 0.85f}, // 面对下注跟注
    {1.0f,  1.0f,  0.85f, 0.5f}, // 过牌
    {0.0f,  0.0f,  0.0f, 0.0f},  // 弃牌
};

// 预计算的 1326 组合表（含手牌类别索引）。函数局部静态，线程安全初始化一次。
struct ComboEntry {
    Combo combo;
    int classIndex;
};

const std::vector<ComboEntry>& comboTable() {
    static const std::vector<ComboEntry>* table = [] {
        std::vector<ComboEntry> t;
        t.reserve(1326);
        for (int a = 0; a < 52; ++a) {
            for (int b = a + 1; b < 52; ++b) {
                const int rankA = a / 4;
                const int suitA = a % 4;
                const int rankB = b / 4;
                const int suitB = b % 4;
                t.push_back({Combo{a, b},
                             preflop::handIndex(rankA, rankB, suitA == suitB)});
            }
        }
        return new std::vector<ComboEntry>(std::move(t));
    }();
    return *table;
}

} // namespace

RangeModel::RangeModel(int playerNum, int depthBucket)
    : playerNum_(playerNum),
      depthBucket_(depthBucket),
      preflopMask_(static_cast<std::size_t>(playerNum), preflop::allHands()),
      comboWeight_(static_cast<std::size_t>(playerNum)),
      combos_(static_cast<std::size_t>(playerNum)),
      combosBuilt_(static_cast<std::size_t>(playerNum), false) {}

void RangeModel::applyPreflop(const PreflopActionView& view) {
    if (view.seat < 0 || view.seat >= playerNum_) return;
    if (view.act == FOLD) return; // 已弃牌座位采样时跳过，范围无需更新

    HandMask mask;
    const int behind = view.behind;
    const int raiserBehind = view.raiserBehind;
    const bool ip = view.inPositionVsRaiser;

    if (view.act == RAISE) {
        if (view.raisesBefore == 0) {
            mask = view.allIn
                ? preflop::openShoveRange(depthBucket_, behind)
                : preflop::openRange(depthBucket_, behind);
        } else if (view.raisesBefore == 1) {
            mask = view.allIn
                ? preflop::threeBetShoveRange(depthBucket_, raiserBehind)
                : (preflop::threeBetRange(depthBucket_, raiserBehind) |
                   preflop::threeBetMixedRange(depthBucket_, raiserBehind));
        } else if (view.raisesBefore == 2) {
            mask = view.allIn
                ? preflop::fourBetShoveRange(depthBucket_)
                : preflop::fourBetRange(depthBucket_);
        } else {
            mask = preflop::fourBetShoveRange(depthBucket_);
        }
    } else { // CALL
        if (view.betAmount == 0) return; // 大盲过牌/补齐不收缩范围
        if (view.allIn) {
            mask = preflop::callShoveRange(depthBucket_);
        } else if (view.raisesBefore == 0) {
            mask = preflop::limpRange(depthBucket_);
        } else if (view.raisesBefore == 1) {
            mask = preflop::callOpenRange(depthBucket_, behind, raiserBehind, ip);
        } else if (view.raisesBefore == 2) {
            mask = preflop::callThreeBetRange(depthBucket_, ip);
        } else {
            mask = preflop::callFourBetRange(depthBucket_, ip);
        }
    }

    if (!mask.any()) mask = preflop::allHands(); // 空范围兜底
    preflopMask_[static_cast<std::size_t>(view.seat)] = std::move(mask);
}

void RangeModel::applyPostflop(const PostflopActionView& view,
                               const int* boardRanks, const int* boardSuits,
                               int boardCount, int boardHighRank) {
    if (view.seat < 0 || view.seat >= playerNum_) return;
    if (view.act == FOLD) return;
    if (boardCount < 3) return; // 无牌面无法分类

    const std::size_t seat = static_cast<std::size_t>(view.seat);
    combosBuilt_[seat] = false; // 权重变化后使已构建的组合缓存失效
    if (comboWeight_[seat].empty()) {
        comboWeight_[seat].assign(comboTable().size(), 1.0f);
    }
    auto& weights = comboWeight_[seat];

    // 动作类别：下注/加注（区分超大额）、跟注、过牌。
    const bool huge = view.allIn || view.betFraction >= 0.7;
    int actionCat;
    if (view.act == RAISE) {
        actionCat = huge ? 1 : 0;
    } else if (view.act == CALL) {
        actionCat = (view.betAmount == 0) ? 3 : 2;
    } else {
        actionCat = 4;
    }

    // 快照旧权重，若收窄后总和过小则回退（避免范围塌缩为空）。
    const std::vector<float> previous = weights;
    float beforeTotal = 0.0f;
    for (float w : previous) beforeTotal += w;

    const auto& table = comboTable();
    for (std::size_t i = 0; i < table.size(); ++i) {
        if (weights[i] <= 0.0f) continue;
        const Combo& c = table[i].combo;
        const postflop::ComboStrength cs = postflop::classifyCombo(
            c.a, c.b, boardRanks, boardSuits, boardCount, boardHighRank,
            /*wheelAllowed=*/true);
        weights[i] *= kNarrow[actionCat][cs.bucket];
    }

    float afterTotal = 0.0f;
    for (float w : weights) afterTotal += w;
    if (afterTotal < 1e-4f && beforeTotal > afterTotal) {
        weights = previous; // 回退到动作前权重
    }
}

const WeightedCombos& RangeModel::combosFor(int seat) {
    static const WeightedCombos kEmpty;
    if (seat < 0 || seat >= playerNum_) return kEmpty;

    const std::size_t idx = static_cast<std::size_t>(seat);
    if (combosBuilt_[idx]) return combos_[idx];

    WeightedCombos wc;
    const auto& table = comboTable();
    const HandMask& mask = preflopMask_[idx];
    const auto& weights = comboWeight_[idx];
    for (std::size_t i = 0; i < table.size(); ++i) {
        if (!mask.test(static_cast<std::size_t>(table[i].classIndex))) continue;
        const float w = weights.empty() ? 1.0f : weights[i];
        if (w <= 0.0f) continue;
        wc.combos.push_back(table[i].combo);
        wc.weights.push_back(w);
    }
    if (wc.combos.empty()) {
        // 兜底：全部组合、均匀权重，保证采样不会失败。
        for (const auto& entry : table) {
            wc.combos.push_back(entry.combo);
            wc.weights.push_back(1.0f);
        }
    }
    combos_[idx] = std::move(wc);
    combosBuilt_[idx] = true;
    return combos_[idx];
}

const std::vector<Combo>& RangeModel::allCombos() {
    static const std::vector<Combo>* combos = [] {
        std::vector<Combo> c;
        c.reserve(1326);
        for (int a = 0; a < 52; ++a) {
            for (int b = a + 1; b < 52; ++b) {
                c.push_back(Combo{a, b});
            }
        }
        return new std::vector<Combo>(std::move(c));
    }();
    return *combos;
}

} // namespace range
} // namespace holdem