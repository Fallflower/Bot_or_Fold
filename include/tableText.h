#ifndef HOLDEM_TABLE_TEXT_H
#define HOLDEM_TABLE_TEXT_H

#include "gameState.h"

#include <ostream>
#include <string>

namespace holdem {

// 将 HandTypeDisplayData 格式化为与 Game::show/showPlayerView 一致的文本。
std::string handTypeDisplayText(const HandTypeDisplayData& data);

// 按座位脱敏的 TableSnapshot 文本渲染。Game::showPlayerView 与在线 CLI
// 共用这一套排版，保证单机与联网观感一致。
void printTableSnapshot(std::ostream& out, const TableSnapshot& table);

} // namespace holdem

#endif
