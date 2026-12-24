#include "gui/app_internal.h"
#include "eui_neo.h"
#include "core/render/text.h"
#include "guiPresentation.h"
#include <cctype>
#include <cstdlib>
#include <string>

namespace app {
AppContext gApp;

const DslAppConfig& dslAppConfig() {
    static const DslAppConfig config = [] {
        int width = 1280;
        int height = 720;
        // 允许通过 BOT_OR_FOLD_WINDOW=宽x高 指定初始窗口尺寸，
        // 便于在不同宽高比下检查设置页布局。
        if (const char* window = std::getenv("BOT_OR_FOLD_WINDOW")) {
            const std::string value(window);
            const std::size_t separator = value.find('x');
            if (separator != std::string::npos) {
                const auto parse = [](const std::string& text) {
                    if (text.empty()) return 0;
                    int result = 0;
                    for (char ch : text) {
                        if (!std::isdigit(static_cast<unsigned char>(ch))) return 0;
                        result = result * 10 + (ch - '0');
                        if (result > 20000) return 0;
                    }
                    return result;
                };
                const int parsedWidth = parse(value.substr(0, separator));
                const int parsedHeight = parse(value.substr(separator + 1));
                if (parsedWidth >= 320 && parsedHeight >= 320) {
                    width = parsedWidth;
                    height = parsedHeight;
                }
            }
        }
        return DslAppConfig{}
            .title("Bot or Fold")
            .pageId("holdem_gui")
            .clearColor(kBackground)
            .windowSize(width, height)
            .fps(90.0)
            .showDebugStatsInTitle(false);
    }();
    return config;
}

void compose(eui::Ui& ui, const eui::Screen& screen) {
    loadLanguage();
    loadSavedSession();
    applyDemoEnvironment();
    static bool demoStarted = false;
    if (!demoStarted) {
        demoStarted = true;
        if (const char* action = std::getenv("BOT_OR_FOLD_AUTO_ROOM")) {
            if (std::string(action) == "create" || std::string(action) == "join") {
                beginOnline();
            }
        }
    }
    if (gApp.state.localHostActive) {
        refreshLocalHostAddresses();
        if (!localHostRunning()) {
            // server 意外退出时不能继续显示“房间中”，回到设置页并清理连接。
            leaveOnline(true);
        }
    }
    if (gApp.state.onlineActive) {
        const holdem::client::RemoteView onlineView = gApp.remote.snapshot();
        if (onlineView.generation != gApp.state.onlinePaintedGeneration) {
            gApp.state.onlinePaintedGeneration = onlineView.generation;
            // EUI 的 retained layer 在重建后需要下一帧才能稳定；一次
            // full paint 可能仍留下旧座位卡片，连续几帧强制重绘。
            gApp.state.onlineFullPaintFrames = 4;
        }
        if (gApp.state.onlineFullPaintFrames > 0) {
            --gApp.state.onlineFullPaintFrames;
            app::detail::requestFullPaint();
        }
    }
    if (gApp.state.onlineActive) ensureOnlineProgress();

    ControllerView view = activeFrontend().view();
    if (!gApp.state.onlineActive) {
        settleEndedRoundIfNeeded(view);
        view = activeFrontend().view();
    }
    updateAnimationSnapshot(view);
    requestFullPaintForViewTransition(view);

    if (gApp.state.onlineActive) {
        const holdem::client::RemoteView remoteView = gApp.remote.snapshot();
        const bool inHand = remoteView.room.has_value()
            && remoteView.room->phase == holdem::protocol::RoomPhase::InHand;
        const bool settled = remoteView.room.has_value()
            && remoteView.room->phase == holdem::protocol::RoomPhase::Settled;
        const std::uint64_t handId = remoteView.table.has_value()
            ? remoteView.table->meta.handId : 0;
        if (inHand && handId != 0 && handId != gApp.state.onlineShownHandId) {
            // 新的一手开始时自动切回牌桌；同一手内允许玩家回到房间页。
            gApp.state.onlineShownHandId = handId;
            gApp.state.onlineShowTable = true;
            app::detail::requestFullPaint();
        }
        const bool showTable = remoteView.table.has_value()
            && gApp.state.onlineShowTable && (inHand || settled);
        if (showTable) composeGame(ui, screen, view);
        else composeOnlineRoom(ui, screen, remoteView);
    } else if (view.hasGame) {
        composeGame(ui, screen, view);
    } else {
        composeSetup(ui, screen);
    }
    composeOnlineStatusOverlay(ui, screen);
    composeError(ui, screen, view);
}


}
