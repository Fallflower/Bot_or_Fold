#ifndef HOLDEM_GAME_CONFIG_H
#define HOLDEM_GAME_CONFIG_H

#include <string>

// 一局/一桌的配置类型。放在核心层，避免服务端依赖 GUI 控制器头文件。
enum class GameMode {
    Standard,
    ShortDeck
};

struct GameConfig {
    std::string playerName;
    int playerCount = 2;
    int initialChips = 200;
    int humanPlayerIndex = 0;
    GameMode mode = GameMode::Standard;
};

// 座位类型：本地真人（离线前端）、远程真人（网络）、Bot。
enum class SeatKind {
    LocalHuman,
    RemoteHuman,
    Bot
};

// 创建牌局时每个座位的初始信息。
struct SeatSpec {
    std::string name;
    int chips = 0;
    SeatKind kind = SeatKind::Bot;
};

// 牌桌规则。默认值与改造前离线行为保持一致。
struct TableRules {
    int initialChips = 200;
    int smallBlind = 1;
    int bigBlind = 2;
    bool topUpBotsEachHand = true;
    bool autoRebuyLocalOnBust = true;
    bool autoRebuyRemoteOnBust = false;
};

#endif
