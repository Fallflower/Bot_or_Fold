#ifndef __HAND_TYPE__H__
#define __HAND_TYPE__H__
#include "card.h"
#include <string>
#include <unordered_map>

struct advancedHandType
{
    // Load pre-split binary file (flush_map + other_map sections)
    bool load(const std::string& bin_path);
    // Convert a raw full hash→rank map into split flush_map/other_map
    void convert(std::unordered_map<uint64_t, int>& strength_map);
    // Lookup: try flush_map first, then ranksHash + other_map
    int operator[](const uint64_t& hash) const;

    std::unordered_map<uint64_t, int> flush_map, other_map;
    bool loaded = false;
};

template<typename NumT>
int advancedEvaluate(const std::vector<Card<NumT>>& cards); //通过查表评估牌型，返回一个整数，整数越大牌型越好

// 标准牌与 Short Deck 各持有独立牌型表；模板参数决定使用哪一份。
// 同一进程首次调用时加载，之后只读，可被多桌并发查询。
template<typename NumT>
bool ensureAdvancedRanker(const std::string& resourcePath);

// 兼容旧接口：加载标准牌牌型表。
bool initAdvancedRanker(const std::string& resourcePath);

#endif
