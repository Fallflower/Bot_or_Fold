#ifndef HOLDEM_CLIENT_DEMO_STARTUP_H
#define HOLDEM_CLIENT_DEMO_STARTUP_H

#include "holdem/client/remote_session.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

namespace holdem::client {

// 仅用于联调脚本：确认服务端已接受入房后原子发布房号，不包含会话令牌。
// 由客户端主线程持有并调用；未设置环境变量时不写文件。
class RoomReadyFile {
public:
    // view 仅在调用期间借用；成功发布后不再写入。I/O 失败静默等待下次调用。
    // 文件路径由调用者的环境配置决定；不与其他实例共享路径，不支持并发调用。
    void notify(const RemoteView& view) {
        if (written_ || (view.phase != SessionPhase::InRoom
                         && view.phase != SessionPhase::InHand)
            || !view.room || view.room->roomCode.empty()) return;
        const char* path = std::getenv("BOT_OR_FOLD_READY_FILE");
        if (path == nullptr || *path == '\0') return;
        const std::string temporary = std::string(path) + ".tmp";
        std::ofstream out(temporary, std::ios::trunc);
        if (!out) return;
        out << view.room->roomCode << '\n';
        out.close();
        if (out && std::rename(temporary.c_str(), path) == 0) written_ = true;
    }

private:
    bool written_ = false;
};

} // namespace holdem::client

#endif
