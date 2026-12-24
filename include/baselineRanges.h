#ifndef HOLDEM_BASELINE_RANGES_H
#define HOLDEM_BASELINE_RANGES_H

// 标准牌（52 张）翻前基线范围表，供 BotPlayer 的翻前决策与
// Game 的范围加权胜率模拟共用。短牌暂不适用。
//
// 169 手牌矩阵索引约定：
//   rank 0..12 对应 2..A；行/列均按此编号。
//   - 对子：row == col（对角线）
//   - 同花：row > col（上三角，hi = row, lo = col）
//   - 非同花：row < col（下三角，hi = col, lo = row）
// 即 handIndex(hi, lo, suited)：对子/同花用 hi*13+lo，非同花用 lo*13+hi。

#include <bitset>
#include <string>

namespace holdem::preflop {

using HandMask = std::bitset<169>;

// 手牌类别索引；rankA/rankB 为 0..12（2..A）。
int handIndex(int rankA, int rankB, bool suited);

// 范围字符串解析（如 "22+, A9s+, KTo+, JJ-99"）。
HandMask parseRange(const std::string& notation);

// 有效筹码深度桶：
// 0 = <=15BB，1 = 15-40BB，2 = 40-100BB，3 = 100-200BB，
// 4 = 200BB 以上（按 300BB 表处理，上限 300BB）。
int depthBucketFromEffectiveBB(double effectiveStackBB);

HandMask allHands();

// 开局加注/全下范围。
HandMask openRange(int depthBucket, int playersBehind);
// 面对 limper 的隔离加注范围。
HandMask isoRange(int depthBucket, int playersBehind);
// 晚位多人 limper 时的入池范围。
HandMask overlimpRange(int depthBucket);
// 大盲隔离 limper 的范围。
HandMask bbIsoRange(int depthBucket);

// 面对一次开局加注时的 3bet 范围；mixed 部分在 BotPlayer 中以 50% 频率混合，
// 对手范围采样时使用两者并集。
HandMask threeBetRange(int depthBucket, int raiserBehind);
HandMask threeBetMixedRange(int depthBucket, int raiserBehind);

// 面对开局加注的跟注范围。
HandMask callOpenRange(int depthBucket, int heroBehind, int raiserBehind,
                       bool inPosition);
// 面对 3bet 的 4bet / 跟注范围。
HandMask fourBetRange(int depthBucket);
HandMask callThreeBetRange(int depthBucket, bool inPosition);
// 面对 4bet 的 5bet 全下 / 跟注范围。
HandMask fourBetShoveRange(int depthBucket);
HandMask callFourBetRange(int depthBucket, bool inPosition);
// 面对全下的范围（用于短码与全下跟注）。
HandMask callShoveRange(int depthBucket);

// 全下开牌范围：识别到 all-in 加注时使用（短码即 push/fold，深码为极化价值）。
HandMask openShoveRange(int depthBucket, int playersBehind);

// 全下 3bet 范围：面对 all-in 加注时的 re-shove 范围。
HandMask threeBetShoveRange(int depthBucket, int raiserBehind);

// 翻前平跟/补齐范围（对手范围建模用）。
HandMask limpRange(int depthBucket);

} // namespace holdem::preflop

#endif
