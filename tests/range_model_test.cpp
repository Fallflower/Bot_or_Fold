// RangeModel 单元测试：翻前行动 → 加权范围映射、翻后收窄、组合合法性、
// 以及同种子下 calcRangeEquity 的确定性（Phase 5）。
#include "baselineRanges.h"
#include "game.h"
#include "player.h"
#include "rangeModel.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace {

using namespace holdem;
namespace hrange = holdem::range;

// 组合 → 169 类索引（与 rangeModel.cpp 内 comboTable 口径一致）。
int classIndexOf(hrange::Combo c) {
    const int rankA = c.a / 4;
    const int rankB = c.b / 4;
    const bool suited = (c.a % 4) == (c.b % 4);
    return preflop::handIndex(rankA, rankB, suited);
}

// wc 中属于某类的第一个组合的权重；不存在返回 -1。
float weightOfClass(const hrange::WeightedCombos& wc, int classIndex) {
    for (std::size_t i = 0; i < wc.combos.size(); ++i) {
        if (classIndexOf(wc.combos[i]) == classIndex) return wc.weights[i];
    }
    return -1.0f;
}

// 某类组合应有的组合数：对子 6，同花 4，杂色 12（4×4 - 4 张同花）。
// 索引口径：对子/同花 = hi*13+lo（hi>lo 或 hi==lo），杂色 = lo*13+hi（lo<hi）。
int comboCountOfClass(int classIndex) {
    const int a = classIndex / 13;
    const int b = classIndex % 13;
    if (a == b) return 6;
    return a > b ? 4 : 12;
}

// 校验加权组合与范围掩码完全一致（无阻挡牌场景：每类组合数齐全）。
void assertMatchesMask(const hrange::WeightedCombos& wc,
                       const preflop::HandMask& expected) {
    std::vector<int> seen(169, 0);
    for (const auto& c : wc.combos) {
        const int idx = classIndexOf(c);
        assert(expected.test(static_cast<std::size_t>(idx)));
        ++seen[static_cast<std::size_t>(idx)];
    }
    for (int idx = 0; idx < 169; ++idx) {
        if (!expected.test(static_cast<std::size_t>(idx))) continue;
        assert(seen[static_cast<std::size_t>(idx)] == comboCountOfClass(idx));
    }
}

hrange::PreflopActionView raiseView(int seat, bool allIn, int raisesBefore,
                                    int behind, int raiserBehind = -1) {
    hrange::PreflopActionView v;
    v.seat = seat;
    v.act = RAISE;
    v.betAmount = allIn ? 200 : 2;
    v.allIn = allIn;
    v.raisesBefore = raisesBefore;
    v.behind = behind;
    v.raiserBehind = raiserBehind;
    v.inPositionVsRaiser = false;
    return v;
}

} // namespace

int main() {
    // ---- 翻前：普通 open → openRange ----
    {
        hrange::RangeModel model(9, 1); // 40BB
        model.applyPreflop(raiseView(4, false, 0, 2)); // BTN 开牌（身后 SB/BB）
        const auto& wc = model.combosFor(4);
        assertMatchesMask(wc, preflop::openRange(1, 2));
        // 抽查：76s/54s 在 BTN 40BB 开牌范围，92o/72o 不在。
        assert(weightOfClass(wc, preflop::handIndex(5, 4, true)) > 0.0f);
        assert(weightOfClass(wc, preflop::handIndex(4, 3, true)) > 0.0f);
        assert(weightOfClass(wc, preflop::handIndex(7, 0, false)) < 0.0f);
        assert(weightOfClass(wc, preflop::handIndex(5, 0, false)) < 0.0f);
    }

    // ---- 翻前：100BB 全下 open → shove 范围，且不同于 openRange ----
    {
        hrange::RangeModel model(9, 2); // 100BB
        model.applyPreflop(raiseView(4, true, 0, 0));
        const auto& wc = model.combosFor(4);
        const auto shove = preflop::openShoveRange(2, 0); // TT+, AQs+, AKo
        assertMatchesMask(wc, shove);
        // 99 在 openRange 但不在 shove 范围：两者确实不同。
        assert(preflop::openRange(2, 0).test(preflop::handIndex(7, 7, true)));
        assert(!shove.test(preflop::handIndex(7, 7, true)));
        assert(weightOfClass(wc, preflop::handIndex(8, 8, true)) > 0.0f); // TT
        assert(weightOfClass(wc, preflop::handIndex(12, 10, true)) > 0.0f); // AQs
        assert(weightOfClass(wc, preflop::handIndex(12, 11, false)) > 0.0f); // AKo
    }

    // ---- 翻前：3bet 全下 → threeBetShoveRange ----
    {
        hrange::RangeModel model(9, 1);
        model.applyPreflop(raiseView(4, true, 1, 0, /*raiserBehind=*/2));
        const auto& wc = model.combosFor(4);
        assertMatchesMask(wc, preflop::threeBetShoveRange(1, 2));
        // kThreeBetShove40[晚位] = 22+, A5s+, A2o+, KTs+, QTs+, JTs, T9s
        assert(weightOfClass(wc, preflop::handIndex(0, 0, true)) > 0.0f); // 22
        assert(weightOfClass(wc, preflop::handIndex(12, 3, true)) > 0.0f); // A5s
        assert(weightOfClass(wc, preflop::handIndex(12, 2, true)) < 0.0f); // A4s
        assert(weightOfClass(wc, preflop::handIndex(8, 7, false)) < 0.0f); // 98o
    }

    // ---- 翻前：跟全下 → callShoveRange ----
    {
        hrange::RangeModel model(9, 1);
        hrange::PreflopActionView v;
        v.seat = 4;
        v.act = CALL;
        v.betAmount = 40;
        v.allIn = true;
        v.raisesBefore = 1;
        v.behind = 0;
        v.raiserBehind = 2;
        model.applyPreflop(v);
        const auto& wc = model.combosFor(4);
        // kCallShove40 = 55+, A6s+, A9o+, KTs+, KJo+, QTs+, JTs, T9s
        assertMatchesMask(wc, preflop::callShoveRange(1));
        assert(weightOfClass(wc, preflop::handIndex(3, 3, true)) > 0.0f); // 55
        assert(weightOfClass(wc, preflop::handIndex(2, 2, true)) < 0.0f); // 44
        assert(weightOfClass(wc, preflop::handIndex(12, 4, true)) > 0.0f); // A6s
        assert(weightOfClass(wc, preflop::handIndex(12, 3, true)) < 0.0f); // A5s
        assert(weightOfClass(wc, preflop::handIndex(12, 7, false)) > 0.0f); // A9o
        assert(weightOfClass(wc, preflop::handIndex(12, 6, false)) < 0.0f); // A8o
    }

    // ---- 翻前：limp 入池 → limpRange ----
    {
        hrange::RangeModel model(9, 1);
        hrange::PreflopActionView v;
        v.seat = 4;
        v.act = CALL;
        v.betAmount = 2;
        v.allIn = false;
        v.raisesBefore = 0;
        v.behind = 0;
        model.applyPreflop(v);
        const auto& wc = model.combosFor(4);
        // kLimp = 22-77, A2s..A9s, K9s, KTs, Q9s, QTs, J9s, JTs, T9s, 98s,
        //        87s, 76s, 65s, 54s, ATo, KTo, QTo, JTo
        assertMatchesMask(wc, preflop::limpRange(1));
        assert(weightOfClass(wc, preflop::handIndex(5, 5, true)) > 0.0f); // 77
        assert(weightOfClass(wc, preflop::handIndex(6, 6, true)) < 0.0f); // 88
        assert(weightOfClass(wc, preflop::handIndex(12, 8, false)) > 0.0f); // ATo
        assert(weightOfClass(wc, preflop::handIndex(12, 7, false)) < 0.0f); // A9o
    }

    // ---- 翻前：FOLD 不收缩范围；非法座位返回空列表 ----
    {
        hrange::RangeModel model(9, 1);
        hrange::PreflopActionView v;
        v.seat = 4;
        v.act = FOLD;
        v.betAmount = 0;
        model.applyPreflop(v);
        const auto& wc = model.combosFor(4);
        assert(wc.combos.size() == 1326); // 弃牌座位采样时由上层跳过
        assert(model.combosFor(-1).combos.empty());
        assert(model.combosFor(9).combos.empty());
    }

    // ---- 翻后收窄的公共装置 ----
    // 牌面 K♥7♦2♣（彩虹干面）：J9o 为空气，KQo 为顶对（强）。
    const int boardRanks[3] = {11, 5, 0};
    const int boardSuits[3] = {2, 1, 0};
    const int boardHigh = 11;
    const int kJ9o = preflop::handIndex(9, 7, false); // J9o（空气）
    const int kKQo = preflop::handIndex(11, 10, false); // KQo（K72 面顶对→强）

    auto applyBet = [&boardRanks, &boardSuits, boardHigh](
                        hrange::RangeModel& model, int seat, bool allIn) {
        hrange::PostflopActionView v;
        v.seat = seat;
        v.street = 1;
        v.act = RAISE;
        v.betAmount = allIn ? 200 : 10;
        v.allIn = allIn;
        v.raiseCountBefore = 0;
        v.betFraction = allIn ? 1.0 : 0.5;
        model.applyPostflop(v, boardRanks, boardSuits, 3, boardHigh);
    };

    // ---- 翻后：普通下注收窄——空气 ×0.15，强牌保留 ----
    {
        hrange::RangeModel model(9, 1);
        model.applyPreflop(raiseView(4, false, 0, 2));
        const auto before = model.combosFor(4);
        applyBet(model, 4, false);
        const auto& after = model.combosFor(4); // 缓存失效后重建
        const float wJ9oBefore = weightOfClass(before, kJ9o);
        const float wJ9oAfter = weightOfClass(after, kJ9o);
        const float wKQoBefore = weightOfClass(before, kKQo);
        const float wKQoAfter = weightOfClass(after, kKQo);
        assert(wJ9oBefore > 0.0f && wKQoBefore > 0.0f);
        // 空气权重缩至 15%（kNarrow[下注][空气]）。
        assert(wJ9oAfter > 0.14f && wJ9oAfter < 0.16f);
        // 顶对（强）权重不变。
        assert(wKQoAfter == wKQoBefore);
        assert(after.totalWeight() > 0.0f);
    }

    // ---- 翻后：过牌——强牌 ×0.5，空气不变 ----
    {
        hrange::RangeModel model(9, 1);
        model.applyPreflop(raiseView(4, false, 0, 2));
        const auto before = model.combosFor(4);
        hrange::PostflopActionView v;
        v.seat = 4;
        v.street = 1;
        v.act = CALL; // betAmount == 0 → 过牌
        v.betAmount = 0;
        model.applyPostflop(v, boardRanks, boardSuits, 3, boardHigh);
        const auto& after = model.combosFor(4);
        assert(weightOfClass(after, kJ9o) == weightOfClass(before, kJ9o));
        const float wKQoBefore = weightOfClass(before, kKQo);
        const float wKQoAfter = weightOfClass(after, kKQo);
        assert(wKQoAfter > 0.49f * wKQoBefore && wKQoAfter < 0.51f * wKQoBefore);
    }

    // ---- 翻后：全下比普通下注收窄更狠（空气 ×0.03 vs ×0.15）----
    {
        hrange::RangeModel normal(9, 1);
        normal.applyPreflop(raiseView(4, false, 0, 2));
        const auto nb = normal.combosFor(4);
        applyBet(normal, 4, false);
        const auto& na = normal.combosFor(4);

        hrange::RangeModel shoveModel(9, 1);
        shoveModel.applyPreflop(raiseView(4, false, 0, 2));
        const auto sb = shoveModel.combosFor(4);
        applyBet(shoveModel, 4, true);
        const auto& sa = shoveModel.combosFor(4);

        const float ratioNormal = weightOfClass(na, kJ9o) / weightOfClass(nb, kJ9o);
        const float ratioShove = weightOfClass(sa, kJ9o) / weightOfClass(sb, kJ9o);
        assert(ratioNormal > 0.14f && ratioNormal < 0.16f);
        assert(ratioShove > 0.02f && ratioShove < 0.04f);
        assert(ratioShove < ratioNormal);
    }

    // ---- 翻后：多街连续动作权重累积且非全零 ----
    {
        hrange::RangeModel model(9, 1);
        model.applyPreflop(raiseView(4, false, 0, 2));
        const auto before = model.combosFor(4);
        applyBet(model, 4, false); // 翻牌下注：空气 ×0.15
        hrange::PostflopActionView check;
        check.seat = 4;
        check.street = 2;
        check.act = CALL; // 转牌过牌：强 ×0.5
        check.betAmount = 0;
        model.applyPostflop(check, boardRanks, boardSuits, 3, boardHigh);
        const auto& after = model.combosFor(4);
        // J9o（空气）：1.0 × 0.15 × 1.0
        const float wJ = weightOfClass(after, kJ9o);
        assert(wJ > 0.14f && wJ < 0.16f);
        // KQo（强）：1.0 × 1.0 × 0.5
        const float wK = weightOfClass(after, kKQo);
        assert(wK > 0.49f && wK < 0.51f);
        assert(after.totalWeight() > 0.0f);
    }

    // ---- 组合合法性：无重复、牌 id 合法、权重为正 ----
    {
        hrange::RangeModel model(9, 1);
        model.applyPreflop(raiseView(4, false, 0, 2));
        applyBet(model, 4, false);
        const auto& wc = model.combosFor(4);
        std::vector<bool> seen(52 * 52, false);
        for (std::size_t i = 0; i < wc.combos.size(); ++i) {
            const int a = wc.combos[i].a;
            const int b = wc.combos[i].b;
            assert(a >= 0 && a < 52);
            assert(b >= 0 && b < 52);
            assert(a < b); // 无重复、无自配对
            assert(wc.weights[i] > 0.0f);
            const std::size_t key = static_cast<std::size_t>(a) * 52 + b;
            assert(!seen[key]);
            seen[key] = true;
        }
    }

    // ---- 确定性：同种子两个 Game 的 calcRangeEquity 结果按位一致 ----
    {
        TableRules rules;
        rules.initialChips = 200;
        std::vector<SeatSpec> seats = {
            {"A", 200, SeatKind::RemoteHuman},
            {"B", 200, SeatKind::RemoteHuman},
            {"C", 200, SeatKind::RemoteHuman},
        };
        Game<CARDNUM> g1(rules, seats, 0, 0xABCDEFULL, -1);
        Game<CARDNUM> g2(rules, seats, 0, 0xABCDEFULL, -1);
        const double w1 = g1.currentDecision().winRate;
        const double w2 = g2.currentDecision().winRate;
        assert(w1 >= 0.0 && w1 <= 100.0);
        assert(w1 == w2); // Phase 5：结果与线程划分无关，同种子按位一致
    }

    return 0;
}
