#include "handType_.h"
#include "resource_locator.h"
#include <fstream>
#include <climits>
#include <mutex>


#define SUIT_0_MASK   0x1111111111111ULL
#define SUIT_1_MASK   0x2222222222222ULL
#define SUIT_2_MASK   0x4444444444444ULL
#define SUIT_3_MASK   0x8888888888888ULL
#define BIT_SUM_0     0x5555555555555ULL
#define BIT_SUM_1     0x3333333333333ULL
// 每种牌型各持有一份只读查表实例。标准牌与 Short Deck 的 key 空间不同，
// 不能共用同一个全局实例，否则同进程多桌混跑时会互相覆盖。
namespace {
template<typename NumT>
advancedHandType& rankerInstance() {
    static advancedHandType instance;
    return instance;
}
} // namespace

template<typename NumT>
bool ensureAdvancedRanker(const std::string& resourcePath) {
    static std::once_flag flag;
    static bool loaded = false;
    std::call_once(flag, [&resourcePath]() {
        loaded = rankerInstance<NumT>().load(resourcePath);
    });
    return loaded;
}

bool initAdvancedRanker(const std::string& resourcePath) {
    return ensureAdvancedRanker<CARDNUM>(resourcePath);
}

// Compress rank bits: for each of the 13 ranks, count how many suits are present
static uint64_t ranksHash(uint64_t cards_hash) {
    cards_hash = (cards_hash & BIT_SUM_0) + ((cards_hash >> 1) & BIT_SUM_0);
    cards_hash = (cards_hash & BIT_SUM_1) + ((cards_hash >> 2) & BIT_SUM_1);
    return cards_hash;
}

// Check whether all cards in the bitmask share one suit
static bool isFlush(uint64_t hash) {
    int cnt = (hash & SUIT_0_MASK) != 0;
    cnt += (hash & SUIT_1_MASK) != 0;
    if (cnt > 1) return false;
    cnt += (hash & SUIT_2_MASK) != 0;
    if (cnt > 1) return false;
    cnt += (hash & SUIT_3_MASK) != 0;
    return cnt <= 1;
}

bool advancedHandType::load(const std::string& bin_path) {
    const std::filesystem::path resolved = holdem::resources::locate(bin_path);
    std::ifstream file(resolved, std::ios::binary);
    if (!file) return false;

    loaded = false;
    flush_map.clear();
    other_map.clear();

    int cnt, val;
    uint64_t key;

    if (!file.read(reinterpret_cast<char*>(&cnt), sizeof(cnt)) || cnt < 0) return false;
    for (int i = 0; i < cnt; i++) {
        if (!file.read(reinterpret_cast<char*>(&key), sizeof(key))
            || !file.read(reinterpret_cast<char*>(&val), sizeof(val))) return false;
        flush_map[key] = val;
    }

    if (!file.read(reinterpret_cast<char*>(&cnt), sizeof(cnt)) || cnt < 0) return false;
    for (int i = 0; i < cnt; i++) {
        if (!file.read(reinterpret_cast<char*>(&key), sizeof(key))
            || !file.read(reinterpret_cast<char*>(&val), sizeof(val))) return false;
        other_map[key] = val;
    }

    file.close();
    loaded = true;
    return true;
}

void advancedHandType::convert(std::unordered_map<uint64_t, int>& strength_map) {
    flush_map.clear();
    other_map.clear();
    for (auto it = strength_map.begin(); it != strength_map.end(); ++it) {
        if (isFlush(it->first))
            flush_map[it->first] = it->second;
        else
            other_map[ranksHash(it->first)] = it->second;
    }
    loaded = true;
}

int advancedHandType::operator[](const uint64_t& hash) const {
    auto it = flush_map.find(hash);
    if (it != flush_map.end()) return it->second;

    uint64_t hash_compressed = ranksHash(hash);
    auto it2 = other_map.find(hash_compressed);
    if (it2 != other_map.end()) return it2->second;

    return -1;
}

// Iterative k-combination generator: calls callback(set[i]...) for each combination
template<typename T, typename F>
void forEachCombination(const std::vector<T>& set, int k, F&& callback) {
    int n = set.size();
    if (k <= 0 || k > n) return;
    std::vector<int> idx(k);
    for (int i = 0; i < k; i++) idx[i] = i;
    while (true) {
        callback(set[idx[0]], set[idx[1]], set[idx[2]], set[idx[3]], set[idx[4]]);
        int i = k - 1;
        while (i >= 0 && idx[i] == n - k + i) i--;
        if (i < 0) break;
        idx[i]++;
        for (int j = i + 1; j < k; j++) idx[j] = idx[j - 1] + 1;
    }
}

template<typename NumT>
int advancedEvaluate(const std::vector<Card<NumT>>& cards) {
    std::vector<int> ints;
    ints.reserve(cards.size());
    for (const auto& c : cards) ints.push_back(c.toInt());

    int best_rank = INT_MAX;
    forEachCombination(ints, 5, [&](int a, int b, int c, int d, int e) {
        uint64_t mask = (1ULL << a) | (1ULL << b) | (1ULL << c) | (1ULL << d) | (1ULL << e);
        int rank = rankerInstance<NumT>()[mask];
        if (rank >= 0 && rank < best_rank) best_rank = rank;
    });

    return best_rank;
}

// Explicit instantiations
template int advancedEvaluate<CARDNUM>(const std::vector<Card<CARDNUM>>&);
template int advancedEvaluate<SHORT_CARDNUM>(const std::vector<Card<SHORT_CARDNUM>>&);
template bool ensureAdvancedRanker<CARDNUM>(const std::string&);
template bool ensureAdvancedRanker<SHORT_CARDNUM>(const std::string&);
