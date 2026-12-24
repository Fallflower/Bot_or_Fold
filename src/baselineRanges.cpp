#include "baselineRanges.h"

#include <algorithm>
#include <cctype>
#include <mutex>
#include <stdexcept>
#include <unordered_map>

namespace holdem::preflop {

namespace {

int rankValue(char c) {
    if (c >= '2' && c <= '9') return c - '2';
    switch (std::toupper(static_cast<unsigned char>(c))) {
    case 'T': return 8;
    case 'J': return 9;
    case 'Q': return 10;
    case 'K': return 11;
    case 'A': return 12;
    default: return -1;
    }
}

void addPair(HandMask& mask, int rank) {
    mask.set(handIndex(rank, rank, true));
}

void addNonPair(HandMask& mask, int hi, int lo, bool suited) {
    if (hi < lo) std::swap(hi, lo);
    if (hi == lo) {
        addPair(mask, hi);
        return;
    }
    mask.set(handIndex(hi, lo, suited));
}

void parseToken(const std::string& token, HandMask& out) {
    if (token.size() < 2) {
        throw std::invalid_argument("invalid range token: " + token);
    }

    // 对子区间：22-JJ / JJ-99
    if (token.size() == 5 && token[2] == '-') {
        const int a1 = rankValue(token[0]);
        const int a2 = rankValue(token[1]);
        const int b1 = rankValue(token[3]);
        const int b2 = rankValue(token[4]);
        if (a1 < 0 || b1 < 0 || a1 != a2 || b1 != b2) {
            throw std::invalid_argument("invalid pair range token: " + token);
        }
        for (int r = std::min(a1, b1); r <= std::max(a1, b1); ++r) {
            addPair(out, r);
        }
        return;
    }

    const int r1 = rankValue(token[0]);
    if (r1 < 0) {
        throw std::invalid_argument("invalid range token: " + token);
    }

    // 单对子：AA / 55；对子+：55+ / 99+
    if (token.size() == 2 && rankValue(token[1]) == r1) {
        addPair(out, r1);
        return;
    }

    const int r2 = rankValue(token[1]);
    if (r2 < 0) {
        throw std::invalid_argument("invalid range token: " + token);
    }
    const bool pair = (r1 == r2);

    std::size_t pos = 2;
    bool suited = true;
    bool bothSuits = false;
    if (pos < token.size()
        && (token[pos] == 's' || token[pos] == 'S'
            || token[pos] == 'o' || token[pos] == 'O')) {
        suited = (std::tolower(static_cast<unsigned char>(token[pos])) == 's');
        ++pos;
    } else if (pos == token.size() || token[pos] == '+') {
        bothSuits = !pair;
    } else {
        throw std::invalid_argument("invalid range token: " + token);
    }

    bool plus = false;
    if (pos < token.size() && token[pos] == '+') {
        plus = true;
        ++pos;
    }
    if (pos != token.size()) {
        throw std::invalid_argument("invalid range token: " + token);
    }

    if (pair) {
        if (plus) {
            for (int r = r1; r <= 12; ++r) addPair(out, r);
        } else {
            addPair(out, r1);
        }
        return;
    }

    const int hi = std::max(r1, r2);
    const int lo = std::min(r1, r2);
    if (bothSuits) {
        addNonPair(out, hi, lo, true);
        addNonPair(out, hi, lo, false);
        return;
    }
    if (plus) {
        // 高牌固定、低牌向上升：A9s+ = A9s, ATs, AJs, AQs, AKs
        for (int low = lo; low < hi; ++low) {
            addNonPair(out, hi, low, suited);
        }
    } else {
        addNonPair(out, hi, lo, suited);
    }
}

HandMask parseRangeUncached(const std::string& notation) {
    HandMask mask;
    std::string token;
    const auto flush = [&]() {
        if (token.empty()) return;
        parseToken(token, mask);
        token.clear();
    };
    for (char c : notation) {
        if (c == ',' || std::isspace(static_cast<unsigned char>(c))) {
            flush();
        } else {
            token.push_back(c);
        }
    }
    flush();
    return mask;
}

HandMask cached(const char* text) {
    static std::mutex mutex;
    static std::unordered_map<std::string, HandMask> cache;
    std::lock_guard<std::mutex> lock(mutex);
    const std::string key(text);
    const auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    HandMask parsed = parseRangeUncached(key);
    cache.emplace(key, parsed);
    return parsed;
}

// 深度桶 -> 100/200/300BB 表索引（0/1/2）。
int deepLevel(int depthBucket) {
    if (depthBucket <= 2) return 0;
    return depthBucket == 3 ? 1 : 2;
}

// 翻前静态位置分桶：0 EP, 1 MP, 2 CO, 3 BTN, 4 SB。
int positionBucket(int playersBehind) {
    if (playersBehind >= 6) return 0;
    if (playersBehind >= 4) return 1;
    if (playersBehind == 3) return 2;
    if (playersBehind == 2) return 3;
    return 4;
}

bool raiserIsEarly(int raiserBehind) {
    return raiserBehind >= 4;
}

// ============================================================================
// 当前使用的标准牌翻前范围表（初始基线版本，100/200/300BB）
// 说明：以下范围按有效筹码深度分桶；15-40BB 暂时复用 100BB 表，
// <=15BB 使用单独的 push/fold 开牌表。范围字符串语法与 parseRange 一致：
//   pairs: "22+", "22-JJ"；suited/offsuit: "A9s+", "AJo+", "76s"。
// ============================================================================

// ---- 100BB 开局加注（RFI）----
// EP : 55+, A9s+, A5s, A4s, KTs+, QTs+, JTs, T9s, ATo+, KJo+
// MP : 44+, A8s+, A5s, A4s, K9s+, Q9s+, J9s+, T9s, 98s, ATo+, KJo+, QJo
// CO : 22+, A2s+, A9o+, K8s+, KTo+, Q8s+, QTo+, J8s+, JTo, T8s+, 98s, 87s, 76s
// BTN: 22+, A2s+, A2o+, K5s+, K9o+, Q7s+, Q9o+, J8s+, J9o+, T7s+, T8o+,
//      98s, 97s, 87s, 86s, 76s, 75s, 65s, 64s, 54s
// SB : 22+, A2s+, A2o+, K7s+, KTo+, Q8s+, QTo+, J8s+, J9o+, T8s+, T9o,
//      98s, 87s, 76s, 65s
//
// ---- 200BB 开局加注（更多同花连牌/小对子）----
// EP : 44+, A9s+, A5s, A4s, A3s, A2s, KTs+, QTs+, JTs, T9s, 98s, ATo+, KJo+
// MP : 33+, A8s+, A5s, A4s, A3s, A2s, K9s+, Q9s+, J9s+, T9s, 98s, 87s,
//      ATo+, KJo+, QJo
// CO : 22+, A2s+, A8o+, K8s+, KTo+, Q8s+, QTo+, J8s+, JTo, T8s+, 98s, 87s,
//      76s, 65s
// BTN: 22+, A2s+, A2o+, K5s+, K9o+, Q7s+, Q9o+, J7s+, J9o+, T7s+, T8o+,
//      98s, 97s, 87s, 86s, 76s, 75s, 65s, 64s, 54s, 53s
// SB : 22+, A2s+, A2o+, K6s+, K9o+, Q8s+, QTo+, J8s+, J9o+, T8s+, T9o,
//      98s, 97s, 87s, 76s, 65s, 54s
//
// ---- 300BB 开局加注（进一步增加同花连牌/小对子，杂色边缘略收紧）----
// EP : 44+, A8s+, A5s, A4s, A3s, A2s, KTs+, QTs+, JTs, T9s, 98s, 87s,
//      ATo+, KJo+
// MP : 33+, A7s+, A5s, A4s, A3s, A2s, K9s+, Q9s+, J9s+, T9s, 98s, 87s, 76s,
//      ATo+, KJo+, QJo
// CO : 22+, A2s+, A8o+, K7s+, KTo+, Q8s+, QTo+, J7s+, JTo, T8s+, 98s, 97s,
//      87s, 76s, 65s, 54s
// BTN: 22+, A2s+, A2o+, K4s+, K8o+, Q6s+, Q9o+, J7s+, J8o+, T7s+, T8o+,
//      98s, 97s, 96s, 87s, 86s, 76s, 75s, 65s, 64s, 54s, 53s, 43s
// SB : 22+, A2s+, A2o+, K6s+, K9o+, Q7s+, Q9o+, J8s+, J9o+, T8s+, T9o,
//      98s, 97s, 87s, 86s, 76s, 65s, 54s
const char* const kOpen[3][5] = {
    {
        "55+, A9s+, A5s, A4s, KTs+, QTs+, JTs, T9s, ATo+, KJo+",
        "44+, A8s+, A5s, A4s, K9s+, Q9s+, J9s+, T9s, 98s, ATo+, KJo+, QJo",
        "22+, A2s+, A9o+, K8s+, KTo+, Q8s+, QTo+, J8s+, JTo, T8s+, 98s, 87s, 76s",
        "22+, A2s+, A2o+, K5s+, K9o+, Q7s+, Q9o+, J8s+, J9o+, T7s+, T8o+, 98s, 97s, 87s, 86s, 76s, 75s, 65s, 64s, 54s",
        "22+, A2s+, A2o+, K7s+, KTo+, Q8s+, QTo+, J8s+, J9o+, T8s+, T9o, 98s, 87s, 76s, 65s",
    },
    {
        "44+, A9s+, A5s, A4s, A3s, A2s, KTs+, QTs+, JTs, T9s, 98s, ATo+, KJo+",
        "33+, A8s+, A5s, A4s, A3s, A2s, K9s+, Q9s+, J9s+, T9s, 98s, 87s, ATo+, KJo+, QJo",
        "22+, A2s+, A8o+, K8s+, KTo+, Q8s+, QTo+, J8s+, JTo, T8s+, 98s, 87s, 76s, 65s",
        "22+, A2s+, A2o+, K5s+, K9o+, Q7s+, Q9o+, J7s+, J9o+, T7s+, T8o+, 98s, 97s, 87s, 86s, 76s, 75s, 65s, 64s, 54s, 53s",
        "22+, A2s+, A2o+, K6s+, K9o+, Q8s+, QTo+, J8s+, J9o+, T8s+, T9o, 98s, 97s, 87s, 76s, 65s, 54s",
    },
    {
        "44+, A8s+, A5s, A4s, A3s, A2s, KTs+, QTs+, JTs, T9s, 98s, 87s, ATo+, KJo+",
        "33+, A7s+, A5s, A4s, A3s, A2s, K9s+, Q9s+, J9s+, T9s, 98s, 87s, 76s, ATo+, KJo+, QJo",
        "22+, A2s+, A8o+, K7s+, KTo+, Q8s+, QTo+, J7s+, JTo, T8s+, 98s, 97s, 87s, 76s, 65s, 54s",
        "22+, A2s+, A2o+, K4s+, K8o+, Q6s+, Q9o+, J7s+, J8o+, T7s+, T8o+, 98s, 97s, 96s, 87s, 86s, 76s, 75s, 65s, 64s, 54s, 53s, 43s",
        "22+, A2s+, A2o+, K6s+, K9o+, Q7s+, Q9o+, J8s+, J9o+, T8s+, T9o, 98s, 97s, 87s, 86s, 76s, 65s, 54s",
    },
};

// ---- <=15BB push/fold 开牌范围 ----
// EP : 22+, A8s+, A5s, A4s, A3s, A2s, KTs+, QTs+, JTs, T9s, ATo+, KJo+
// MP : 22+, A7s+, A5s, A4s, A3s, A2s, K9s+, Q9s+, J9s+, T9s, 98s, ATo+, KJo+, QJo
// CO : 22+, A2s+, A7o+, K8s+, KTo+, Q8s+, QTo+, J8s+, JTo, T8s+, 98s, 87s, 76s
// BTN: 22+, A2s+, A2o+, K5s+, K9o+, Q7s+, Q9o+, J7s+, J8o+, T7s+, T8o+,
//      98s, 97s, 87s, 86s, 76s, 75s, 65s, 64s, 54s, 53s
// SB : 22+, A2s+, A2o+, K5s+, K8o+, Q7s+, Q9o+, J7s+, J9o+, T7s+, T8o+,
//      98s, 97s, 87s, 76s, 65s, 54s
const char* const kShortOpen[5] = {
    "22+, A8s+, A5s, A4s, A3s, A2s, KTs+, QTs+, JTs, T9s, ATo+, KJo+",
    "22+, A7s+, A5s, A4s, A3s, A2s, K9s+, Q9s+, J9s+, T9s, 98s, ATo+, KJo+, QJo",
    "22+, A2s+, A7o+, K8s+, KTo+, Q8s+, QTo+, J8s+, JTo, T8s+, 98s, 87s, 76s",
    "22+, A2s+, A2o+, K5s+, K9o+, Q7s+, Q9o+, J7s+, J8o+, T7s+, T8o+, 98s, 97s, 87s, 86s, 76s, 75s, 65s, 64s, 54s, 53s",
    "22+, A2s+, A2o+, K5s+, K8o+, Q7s+, Q9o+, J7s+, J9o+, T7s+, T8o+, 98s, 97s, 87s, 76s, 65s, 54s",
};

// 隔离 limper 时在开局范围上追加的投机牌
// 22-55, A2s, A3s, A4s, A5s, KTs, KJs, KQs, QTs, QJs, JTs, T9s, 98s, 87s,
// 76s, 65s, 54s
const char* const kIsoExtra =
    "22-55, A2s, A3s, A4s, A5s, KTs, KJs, KQs, QTs, QJs, JTs, T9s, 98s, 87s, 76s, 65s, 54s";

// 晚位多人 limper 入池范围
const char* const kOverlimp[3] = {
    "22-66, A2s, A3s, A4s, A5s, K9s, Q9s, J9s, T9s, 98s, 87s, 76s, 65s, 54s, ATo, KTo, QTo, JTo",
    "22-77, A2s, A3s, A4s, A5s, A6s, A7s, A8s, A9s, K9s, Q9s, J9s, T9s, 98s, 87s, 76s, 65s, 54s, ATo, KTo, QTo, JTo",
    "22-88, A2s, A3s, A4s, A5s, A6s, A7s, A8s, A9s, K9s, KTs, Q9s, QTs, J9s, JTs, T9s, 98s, 87s, 76s, 65s, 54s, ATo, KTo, QTo, JTo",
};

// 大盲隔离 limper 范围
const char* const kBBIso[3] = {
    "88+, ATs+, AJo+, KQs, KJs, QJs, JTs",
    "88+, ATs+, AJo+, KQs, KJs, QJs, JTs, T9s, 98s, A9s, A5s",
    "88+, A9s+, AJo+, KQs, KJs, QJs, JTs, T9s, 98s, 87s, A5s",
};

// ---- 3bet 范围 ----
// 价值：vs EP/MP = QQ+, AKs, AKo；vs CO/BTN/SB = JJ+, AQs+, AKo
// 诈唬（纯）：
//   100BB vs 早位 = A5s, A4s；vs 晚位 = A5s, A4s, KQs
//   200BB vs 早位 = A5s, A4s, KQs；vs 晚位 = A5s, A4s, A3s, KQs, QJs
//   300BB vs 早位 = A5s, A4s, A3s, KQs；vs 晚位 = A5s, A4s, A3s, A2s, KQs, QJs
const char* const kThreeBetValue[2] = {
    "QQ+, AKs, AKo",
    "JJ+, AQs+, AKo",
};
const char* const kThreeBetBluff[3][2] = {
    {"A5s, A4s", "A5s, A4s, KQs"},
    {"A5s, A4s, KQs", "A5s, A4s, A3s, KQs, QJs"},
    {"A5s, A4s, A3s, KQs", "A5s, A4s, A3s, A2s, KQs, QJs"},
};
// 50% 混合的 3bet 边界牌
//   100BB 早/晚 = QJs / QJs, JTs
//   200BB 早/晚 = QJs / JTs, T9s
//   300BB 早/晚 = QJs, JTs / JTs, T9s, 98s
const char* const kThreeBetMixed[3][2] = {
    {"QJs", "QJs, JTs"},
    {"QJs", "JTs, T9s"},
    {"QJs, JTs", "JTs, T9s, 98s"},
};

// ---- 面对开局加注的跟注范围（非盲注位）----
// 分类：0 = IP vs 早位，1 = IP vs 晚位，2 = OOP vs 早位，3 = OOP vs 晚位。
// 100BB:
//   IP早: 22-JJ, AQs, AJs, ATs, KQs, KJs, QJs, JTs, T9s, 98s
//   IP晚: 22-TT, AQs, AJs, ATs, A9s, KQs, KJs, KTs, QJs, QTs, JTs, T9s,
//         98s, 87s, 76s, AQo, AJo
//   OOP早: 22-99, AQs, AJs, KQs, KJs, QJs, JTs, T9s
//   OOP晚: 22-99, AQs, AJs, ATs, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s,
//          87s, AQo, AJo
// 200BB（level=1）：
//   IP早: 22-JJ, AQs, AJs, ATs, A9s, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s,
//         87s, 76s, 65s, A5s, A4s
//   IP晚: 22-TT, AQs, AJs, ATs, A9s, A8s, KQs, KJs, KTs, QJs, QTs, JTs, T9s,
//         98s, 87s, 76s, 65s, 54s, J9s, T8s, AQo, AJo
//   OOP早: 22-99, AQs, AJs, ATs, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 87s,
//          76s, A5s, A4s
//   OOP晚: 22-99, AQs, AJs, ATs, A9s, A8s, KQs, KJs, KTs, QJs, QTs, JTs, T9s,
//          98s, 87s, 76s, 65s, AQo, AJo, KQo
// 300BB（level=2）：
//   IP早: 22-JJ, AQs, AJs, ATs, A9s, A8s, KQs, KJs, KTs, QJs, QTs, JTs, T9s,
//         98s, 87s, 76s, 65s, 54s, J9s, T8s, A5s, A4s, A3s, A2s
//   IP晚: 22-TT, AQs, AJs, ATs, A9s, A8s, A7s, A6s, KQs, KJs, KTs, QJs, QTs,
//         Q9s, JTs, J9s, T9s, T8s, 98s, 97s, 87s, 76s, 65s, 54s, A5s, A4s,
//         A3s, A2s, AQo, AJo
//   OOP早: 22-99, AQs, AJs, ATs, A9s, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s,
//          87s, 76s, 65s, 54s, A5s, A4s, A3s
//   OOP晚: 22-99, AQs, AJs, ATs, A9s, A8s, KQs, KJs, KTs, QJs, QTs, JTs, T9s,
//          98s, 97s, 87s, 76s, 65s, 54s, A5s, A4s, A3s, A2s, AQo, AJo, KQo
const char* const kCallOpen[3][4] = {
    {
        "22-JJ, AQs, AJs, ATs, KQs, KJs, QJs, JTs, T9s, 98s",
        "22-TT, AQs, AJs, ATs, A9s, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 87s, 76s, AQo, AJo",
        "22-99, AQs, AJs, KQs, KJs, QJs, JTs, T9s",
        "22-99, AQs, AJs, ATs, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 87s, AQo, AJo",
    },
    {
        "22-JJ, AQs, AJs, ATs, A9s, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 87s, 76s, 65s, A5s, A4s",
        "22-TT, AQs, AJs, ATs, A9s, A8s, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 87s, 76s, 65s, 54s, J9s, T8s, AQo, AJo",
        "22-99, AQs, AJs, ATs, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 87s, 76s, A5s, A4s",
        "22-99, AQs, AJs, ATs, A9s, A8s, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 87s, 76s, 65s, AQo, AJo, KQo",
    },
    {
        "22-JJ, AQs, AJs, ATs, A9s, A8s, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 87s, 76s, 65s, 54s, J9s, T8s, A5s, A4s, A3s, A2s",
        "22-TT, AQs, AJs, ATs, A9s, A8s, A7s, A6s, KQs, KJs, KTs, QJs, QTs, Q9s, JTs, J9s, T9s, T8s, 98s, 97s, 87s, 76s, 65s, 54s, A5s, A4s, A3s, A2s, AQo, AJo",
        "22-99, AQs, AJs, ATs, A9s, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 87s, 76s, 65s, 54s, A5s, A4s, A3s",
        "22-99, AQs, AJs, ATs, A9s, A8s, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 97s, 87s, 76s, 65s, 54s, A5s, A4s, A3s, A2s, AQo, AJo, KQo",
    },
};

// SB 冷跟注范围（OOP，按小对子+同花牌为主）
//   100BB: 22-88, AQs, AJs, ATs, KQs, KJs, QJs, JTs, T9s, 98s
//   200BB: 22-88, AQs, AJs, ATs, A9s, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s,
//          87s, 76s, 65s, 54s
//   300BB: 200BB 基础 + A8s, 97s, A5s, A4s
const char* const kCallOpenSB[3] = {
    "22-88, AQs, AJs, ATs, KQs, KJs, QJs, JTs, T9s, 98s",
    "22-88, AQs, AJs, ATs, A9s, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 87s, 76s, 65s, 54s",
    "22-88, AQs, AJs, ATs, A9s, A8s, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 97s, 87s, 76s, 65s, 54s, A5s, A4s",
};

// 大盲防守范围（因底池赔率更宽；深度越深加入更多同花连牌/Ax）
//   100BB: 22-99, AQs, AJs, ATs, A9s, A8s, KQs, KJs, KTs, QJs, QTs, JTs, T9s,
//          98s, 87s, 76s, 65s, AQo, AJo, KQo
//   200BB: 100BB 基础 + A7s, Q9s, J9s, T8s, 97s, 86s, 75s, 54s
//   300BB: 200BB 基础 + A6s, A5s, K9s, T7s, 96s, 64s
const char* const kCallOpenBB[3] = {
    "22-99, AQs, AJs, ATs, A9s, A8s, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 87s, 76s, 65s, AQo, AJo, KQo",
    "22-99, AQs, AJs, ATs, A9s, A8s, A7s, KQs, KJs, KTs, QJs, QTs, Q9s, JTs, J9s, T9s, T8s, 98s, 97s, 87s, 86s, 76s, 75s, 65s, 54s, AQo, AJo, KQo",
    "22-99, AQs, AJs, ATs, A9s, A8s, A7s, A6s, A5s, KQs, KJs, KTs, K9s, QJs, QTs, Q9s, JTs, J9s, T9s, T8s, T7s, 98s, 97s, 96s, 87s, 86s, 76s, 75s, 65s, 64s, 54s, AQo, AJo, KQo",
};

// ---- 面对 3bet：跟注范围 ----
//   100BB OOP: JJ-99, AQs, KQs
//   100BB IP : JJ-99, AQs, AJs, KQs, QJs, JTs
//   200BB OOP: JJ-99, TT, AQs, AJs, KQs, QJs, JTs, 98s
//   200BB IP : JJ-99, TT, AQs, AJs, ATs, KQs, QJs, QTs, JTs, T9s, 98s, 87s
//   300BB OOP: JJ-99, TT, 88, AQs, AJs, ATs, KQs, QJs, JTs, T9s, 98s, 87s
//   300BB IP : JJ-88, AQs, AJs, ATs, A9s, KQs, QJs, QTs, JTs, T9s, 98s, 97s,
//              87s, 76s, A5s
const char* const kCallThreeBet[3][2] = {
    {
        "JJ-99, AQs, KQs",                                      // OOP
        "JJ-99, AQs, AJs, KQs, QJs, JTs",                       // IP
    },
    {
        "JJ-99, TT, AQs, AJs, KQs, QJs, JTs, 98s",
        "JJ-99, TT, AQs, AJs, ATs, KQs, QJs, QTs, JTs, T9s, 98s, 87s",
    },
    {
        "JJ-99, TT, 88, AQs, AJs, ATs, KQs, QJs, JTs, T9s, 98s, 87s",
        "JJ-88, AQs, AJs, ATs, A9s, KQs, QJs, QTs, JTs, T9s, 98s, 97s, 87s, 76s, A5s",
    },
};

// 面对 3bet 的 4bet 范围（价值 + 阻挡牌诈唬）
//   100BB: QQ+, AKs, AKo, A5s, A4s
//   200BB: QQ+, AKs, AKo, A5s, A4s, A3s
//   300BB: QQ+, AKs, AKo, A5s, A4s, A3s, A2s
const char* const kFourBet[3] = {
    "QQ+, AKs, AKo, A5s, A4s",
    "QQ+, AKs, AKo, A5s, A4s, A3s",
    "QQ+, AKs, AKo, A5s, A4s, A3s, A2s",
};

// 面对 4bet 的跟注范围
//   100BB OOP/IP: JJ, AQs / JJ, TT, AQs, AJs, KQs
//   200BB OOP/IP: JJ, TT, AQs, KQs / JJ, TT, 99, AQs, AJs, KQs, QJs, JTs
//   300BB OOP/IP: JJ, TT, AQs, AJs, KQs, QJs /
//                 JJ, TT, 99, 88, AQs, AJs, ATs, KQs, QJs, JTs, T9s
const char* const kCallFourBet[3][2] = {
    {"JJ, AQs", "JJ, TT, AQs, AJs, KQs"},
    {"JJ, TT, AQs, KQs", "JJ, TT, 99, AQs, AJs, KQs, QJs, JTs"},
    {"JJ, TT, AQs, AJs, KQs, QJs", "JJ, TT, 99, 88, AQs, AJs, ATs, KQs, QJs, JTs, T9s"},
};

// 面对 4bet/全下的 5bet 范围：
//   <=40BB: JJ+, AQs+, AKo（用于短码 push/fold 与全下）
//   100BB+: QQ+, AKs, AKo
//
// 翻前平跟/补齐范围（对手建模）：
//   22-77, A2s, A3s, A4s, A5s, A6s, A7s, A8s, A9s, K9s, KTs, Q9s, QTs,
//   J9s, JTs, T9s, 98s, 87s, 76s, 65s, 54s, ATo, KTo, QTo, JTo
const char* const kLimp =
    "22-77, A2s, A3s, A4s, A5s, A6s, A7s, A8s, A9s, K9s, KTs, Q9s, QTs, J9s, JTs, T9s, 98s, 87s, 76s, 65s, 54s, ATo, KTo, QTo, JTo";

// ============================================================================
// 15-40BB 短码表（depthBucket == 1）。比 100BB 收紧边缘投机牌；3bet/4bet 以
// 价值为主，几乎不含纯诈唬（短码诈唬加注套池后难以再弃牌，泄漏大）。
// 数值为基线近似，后续可由自对弈校准。
// ============================================================================

// ---- 40BB 开局加注（RFI）----
const char* const kOpen40[5] = {
    "66+, A9s+, A5s, A4s, KTs+, QTs+, JTs, ATo+, KJo+",                    // EP
    "55+, A8s+, A5s, A4s, K9s+, Q9s+, J9s+, T9s, 98s, ATo+, KJo+, QJo",    // MP
    "22+, A2s+, A7o+, K8s+, KTo+, Q8s+, QTo+, J8s+, JTo, T8s+, 98s, 87s, 76s", // CO
    "22+, A2s+, A2o+, K5s+, K9o+, Q7s+, Q9o+, J7s+, J9o+, T7s+, T8o+, 98s, 97s, 87s, 86s, 76s, 75s, 65s, 64s, 54s", // BTN
    "22+, A2s+, A2o+, K7s+, KTo+, Q8s+, QTo+, J8s+, J9o+, T8s+, T9o, 98s, 87s, 76s, 65s", // SB
};

// ---- 40BB 3bet ----
// 价值：vs EP/MP = KK+, AKs；vs CO/BTN/SB = QQ+, AQs+, AKo
// 诈唬（纯）：A5s, A4s（比 100BB 少，短码诈唬加注套池风险高）
const char* const kThreeBetValue40[2] = {
    "KK+, AKs",
    "QQ+, AQs+, AKo",
};
const char* const kThreeBetBluff40[2] = {
    "A5s, A4s",
    "A5s, A4s",
};
// 50% 混合的 3bet 边界牌（40BB 比 100BB 更窄）
const char* const kThreeBetMixed40[2] = {
    "QJs",
    "JTs, QJs",
};

// ---- 40BB 面对开局加注的跟注范围（非盲注位）----
// 分类：0 = IP vs 早位，1 = IP vs 晚位，2 = OOP vs 早位，3 = OOP vs 晚位
const char* const kCallOpen40[4] = {
    "22-TT, AQs, AJs, ATs, KQs, KJs, QJs, JTs, T9s",                          // IP vs 早
    "22-TT, AQs, AJs, ATs, A9s, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 87s, AJo", // IP vs 晚
    "22-99, AQs, AJs, KQs, KJs, QJs, JTs, T9s",                               // OOP vs 早
    "22-99, AQs, AJs, ATs, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 87s, AJo", // OOP vs 晚
};
// SB 冷跟注（40BB）
const char* const kCallOpenSB40 =
    "22-88, AQs, AJs, ATs, KQs, KJs, QJs, JTs, T9s, 98s";
// 大盲防守（40BB，因底池赔率更宽）
const char* const kCallOpenBB40 =
    "22-99, AQs, AJs, ATs, A9s, A8s, KQs, KJs, KTs, QJs, QTs, JTs, T9s, 98s, 87s, 76s, 65s, AJo, KQo";

// ---- 40BB 面对 3bet 的 4bet / 跟注 ----
// 4bet：价值为主，无纯诈唬（短码 4bet 诈唬套池后难弃）
const char* const kFourBet40 = "QQ+, AKs, AKo";
const char* const kCallThreeBet40[2] = {
    "JJ-99, AQs, KQs",                       // OOP
    "JJ-99, AQs, AJs, KQs, QJs, JTs",        // IP
};
const char* const kCallFourBet40[2] = {
    "JJ, AQs",
    "JJ, TT, AQs, AJs, KQs",
};

// 大盲隔离 limper（40BB）
const char* const kBBIso40 =
    "77+, ATs+, AJo+, KQs, KJs, QJs, JTs, T9s";

// ============================================================================
// 全下（shove）范围：供 RangeModel 在识别到 all-in 行动时使用，以及短码
// push/fold 策略。<=15BB 的 open shove 即 push/fold（kShortOpen）。
// ============================================================================

// 40BB open shove：比正常 open 略宽，接近 push/fold 但保留一些价值牌
const char* const kOpenShove40[5] = {
    "22+, A9s+, A5s, A4s, KTs+, QTs+, JTs, ATo+, KJo+",
    "22+, A8s+, A5s, A4s, K9s+, Q9s+, J9s+, T9s, 98s, ATo+, KJo+, QJo",
    "22+, A2s+, A7o+, K8s+, KTo+, Q8s+, QTo+, J8s+, JTo, T8s+, 98s, 87s, 76s",
    "22+, A2s+, A2o+, K5s+, K9o+, Q7s+, Q9o+, J7s+, J9o+, T7s+, T8o+, 98s, 97s, 87s, 86s, 76s, 75s, 65s, 64s, 54s",
    "22+, A2s+, A2o+, K7s+, KTo+, Q8s+, QTo+, J8s+, J9o+, T8s+, T9o, 98s, 87s, 76s, 65s",
};
// 40BB 3bet shove：比 open shove 稍紧
const char* const kThreeBetShove40[2] = {
    "22+, A9s+, A5s, A4s, KTs+, QTs+, JTs, ATo+",
    "22+, A5s+, A2o+, KTs+, QTs+, JTs, T9s",
};
// 深码（>=40BB）open shove：紧价值范围（深码全下罕见且极化）
const char* const kOpenShoveDeep = "TT+, AQs+, AKo";
// 深码 3bet shove
const char* const kThreeBetShoveDeep = "JJ+, AQs+, AKo";

// 跟全下范围：
// <=15BB：非常宽（接近 push/fold call，拿到任何对子/A/x 都跟）
const char* const kCallShoveShort =
    "22+, A2s+, A5o+, K5s+, K9o+, Q7s+, Q9o+, J7s+, T7s+, 97s+, 86s+, 75s+, 65s";
// 40BB：中等
const char* const kCallShove40 = "55+, A6s+, A9o+, KTs+, KJo+, QTs+, JTs, T9s";
// >=100BB：紧
const char* const kCallShoveDeep = "QQ+, AKs, AKo";

} // namespace

int handIndex(int rankA, int rankB, bool suited) {
    int hi = std::max(rankA, rankB);
    int lo = std::min(rankA, rankB);
    if (hi < 0) hi = 0;
    if (hi > 12) hi = 12;
    if (lo < 0) lo = 0;
    if (lo > 12) lo = 12;
    if (hi == lo) return hi * 13 + lo;
    if (suited) return hi * 13 + lo;
    return lo * 13 + hi;
}

HandMask parseRange(const std::string& notation) {
    return parseRangeUncached(notation);
}

int depthBucketFromEffectiveBB(double effectiveStackBB) {
    if (!(effectiveStackBB > 0.0)) return 2; // 未提供时按 100BB 处理
    if (effectiveStackBB <= 15.0) return 0;
    if (effectiveStackBB <= 40.0) return 1;
    if (effectiveStackBB <= 100.0) return 2;
    if (effectiveStackBB <= 200.0) return 3;
    return 4;
}

HandMask allHands() {
    HandMask mask;
    mask.set();
    return mask;
}

HandMask bbIsoRange(int depthBucket) {
    if (depthBucket == 1) return cached(kBBIso40);
    return cached(kBBIso[deepLevel(depthBucket)]);
}

HandMask openRange(int depthBucket, int playersBehind) {
    if (depthBucket <= 0) {
        return cached(kShortOpen[positionBucket(playersBehind)]);
    }
    if (playersBehind <= 0) return bbIsoRange(depthBucket);
    if (depthBucket == 1) {
        return cached(kOpen40[positionBucket(playersBehind)]);
    }
    const int level = deepLevel(depthBucket);
    return cached(kOpen[level][positionBucket(playersBehind)]);
}

HandMask isoRange(int depthBucket, int playersBehind) {
    return openRange(depthBucket, playersBehind) | cached(kIsoExtra);
}

HandMask overlimpRange(int depthBucket) {
    return cached(kOverlimp[deepLevel(depthBucket)]);
}

HandMask threeBetRange(int depthBucket, int raiserBehind) {
    const int early = raiserIsEarly(raiserBehind) ? 0 : 1;
    if (depthBucket == 1) {
        return cached(kThreeBetValue40[early]) | cached(kThreeBetBluff40[early]);
    }
    const int level = deepLevel(depthBucket);
    return cached(kThreeBetValue[early]) | cached(kThreeBetBluff[level][early]);
}

HandMask threeBetMixedRange(int depthBucket, int raiserBehind) {
    const int early = raiserIsEarly(raiserBehind) ? 0 : 1;
    if (depthBucket == 1) {
        return cached(kThreeBetMixed40[early]);
    }
    const int level = deepLevel(depthBucket);
    return cached(kThreeBetMixed[level][early]);
}

HandMask callOpenRange(int depthBucket, int heroBehind, int raiserBehind,
                       bool inPosition) {
    if (depthBucket == 1) {
        if (heroBehind <= 0) return cached(kCallOpenBB40);
        if (heroBehind == 1) return cached(kCallOpenSB40);
        const int cat = (inPosition ? 0 : 2)
            + (raiserIsEarly(raiserBehind) ? 0 : 1);
        return cached(kCallOpen40[cat]);
    }
    const int level = deepLevel(depthBucket);
    if (heroBehind <= 0) return cached(kCallOpenBB[level]);
    if (heroBehind == 1) return cached(kCallOpenSB[level]);
    const int cat = (inPosition ? 0 : 2)
        + (raiserIsEarly(raiserBehind) ? 0 : 1);
    return cached(kCallOpen[level][cat]);
}

HandMask fourBetRange(int depthBucket) {
    if (depthBucket == 1) return cached(kFourBet40);
    return cached(kFourBet[deepLevel(depthBucket)]);
}

HandMask callThreeBetRange(int depthBucket, bool inPosition) {
    if (depthBucket == 1) return cached(kCallThreeBet40[inPosition ? 1 : 0]);
    return cached(kCallThreeBet[deepLevel(depthBucket)][inPosition ? 1 : 0]);
}

HandMask fourBetShoveRange(int depthBucket) {
    if (depthBucket <= 1) return cached("JJ+, AQs+, AKo");
    return cached("QQ+, AKs, AKo");
}

HandMask callFourBetRange(int depthBucket, bool inPosition) {
    if (depthBucket == 1) return cached(kCallFourBet40[inPosition ? 1 : 0]);
    return cached(kCallFourBet[deepLevel(depthBucket)][inPosition ? 1 : 0]);
}

HandMask callShoveRange(int depthBucket) {
    if (depthBucket <= 0) return cached(kCallShoveShort);
    if (depthBucket == 1) return cached(kCallShove40);
    return cached(kCallShoveDeep);
}

HandMask openShoveRange(int depthBucket, int playersBehind) {
    if (depthBucket <= 0) {
        return cached(kShortOpen[positionBucket(playersBehind)]);
    }
    if (depthBucket == 1) {
        return cached(kOpenShove40[positionBucket(playersBehind)]);
    }
    return cached(kOpenShoveDeep);
}

HandMask threeBetShoveRange(int depthBucket, int raiserBehind) {
    const int early = raiserIsEarly(raiserBehind) ? 0 : 1;
    if (depthBucket <= 0) {
        // <=15BB：3bet 全下与 push/fold 范围接近，按开牌位置取宽范围。
        return cached(kShortOpen[positionBucket(raiserBehind)]);
    }
    if (depthBucket == 1) {
        return cached(kThreeBetShove40[early]);
    }
    return cached(kThreeBetShoveDeep);
}

HandMask limpRange(int depthBucket) {
    (void)depthBucket;
    return cached(kLimp);
}

} // namespace holdem::preflop
