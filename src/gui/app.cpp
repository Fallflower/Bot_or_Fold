#include "eui_neo.h"
#include "core/render/text.h"
#include "gameController.h"
#include "gui/localHost.h"
#include "cliText.h"
#include "guiPresentation.h"
#include "holdem/client/remote_session.h"
#include "holdem/client/demo_startup.h"
#include "position.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace app {
namespace {

constexpr int kSetupWidth = 640;
constexpr int kSetupHeight = 820;
constexpr int kTableWidth = 1920;
constexpr int kTableHeight = 1080;
constexpr float kPi = 3.14159265358979323846f;

constexpr eui::Color kBackground{0.055f, 0.070f, 0.065f, 1.0f};
constexpr eui::Color kSurface{0.095f, 0.110f, 0.105f, 1.0f};
constexpr eui::Color kSurfaceRaised{0.135f, 0.150f, 0.142f, 1.0f};
constexpr eui::Color kBorder{0.25f, 0.29f, 0.27f, 1.0f};
constexpr eui::Color kText{0.94f, 0.96f, 0.95f, 1.0f};
constexpr eui::Color kMuted{0.62f, 0.68f, 0.65f, 1.0f};
constexpr eui::Color kGreen{0.12f, 0.55f, 0.34f, 1.0f};
constexpr eui::Color kGreenHover{0.15f, 0.64f, 0.40f, 1.0f};
constexpr eui::Color kGreenPressed{0.09f, 0.45f, 0.28f, 1.0f};
constexpr eui::Color kFelt{0.035f, 0.30f, 0.17f, 1.0f};
constexpr eui::Color kFeltEdge{0.10f, 0.48f, 0.27f, 1.0f};
constexpr eui::Color kRed{0.66f, 0.20f, 0.22f, 1.0f};
constexpr eui::Color kRedHover{0.76f, 0.25f, 0.27f, 1.0f};
constexpr eui::Color kRedPressed{0.55f, 0.15f, 0.17f, 1.0f};
constexpr eui::Color kGold{0.82f, 0.60f, 0.17f, 1.0f};
constexpr eui::Color kGoldHover{0.91f, 0.68f, 0.22f, 1.0f};
constexpr eui::Color kGoldPressed{0.70f, 0.49f, 0.12f, 1.0f};

#if defined(__ANDROID__)
// Android 是 edge-to-edge 绘制，y=18 会落在系统状态栏后面；下移
// 到状态栏下方，保证断线提示的文字完整可见。
constexpr float kOnlineStatusTop = 56.0f;
constexpr float kGameSafeTop = 56.0f;
constexpr float kGameSafeBottom = 24.0f;
#else
constexpr float kOnlineStatusTop = 18.0f;
constexpr float kGameSafeTop = 0.0f;
constexpr float kGameSafeBottom = 0.0f;
#endif

#if defined(__ANDROID__)
// Android 的默认玩法是手机热点/局域网自建房间；桌面端保持连接远程
// 服务器的历史行为，同时允许在表单中切换。
constexpr bool kDefaultLocalServer = true;
#else
constexpr bool kDefaultLocalServer = false;
#endif

// ============================================================================
// 牌桌布局手动调节区
// ============================================================================
// 比例值均基于 EUI 的逻辑尺寸（Screen 或父容器），不是显示器物理像素。
// 调整时建议一次只修改一组：牌桌外框 -> 玩家框 -> 手牌 -> 公共牌。
namespace table_layout {

// 整个牌桌页面占窗口的比例；剩余空间作为四周留白。
constexpr float kShellWidthRatio = 0.96f;
constexpr float kShellHeightRatio = 0.96f;
constexpr float kShellMinWidth = 640.0f;
constexpr float kShellMinHeight = 360.0f;
constexpr float kShellPadding = 14.0f;
// Header 包含标题和其下方的 Table setup 按钮。
constexpr float kHeaderHeight = 88.0f;
constexpr float kSectionGap = 8.0f;
constexpr float kFooterHeight = 64.0f;

// 绿色椭圆桌面相对于可用牌桌区域的尺寸和起点。
constexpr float kTableXRatio = 0.115f;
constexpr float kTableYRatio = 0.115f;
constexpr float kTableWidthRatio = 0.77f;
constexpr float kTableHeightRatio = 0.69f;

// 玩家信息框尺寸。
// 8、9 人桌使用 crowded 宽度，人数较少时使用 normal 宽度。
constexpr int kCrowdedPlayerCount = 8;
constexpr float kCrowdedSeatWidthRatio = 0.18f;
constexpr float kNormalSeatWidthRatio = 0.24f;
constexpr float kSeatMinWidth = 100.0f;
constexpr float kSeatMaxWidth = 500.0f;
// 增大该值会增加整个玩家信息框的高度。
constexpr float kSeatHeightToWidth = 0.56f;
// 宽屏上按宽度比例得到的座位可能过高，挤压公共牌；限制座位高度
// 最多占牌桌区域的 28%，宽度随高度等比收缩。
constexpr float kSeatMaxHeightRatio = 0.28f;

// 玩家围绕桌面的椭圆半径。数值越大，玩家框越靠近窗口边缘。
constexpr float kSeatRadiusXRatio = 0.39f;
constexpr float kSeatRadiusYRatio = 0.34f;
constexpr float kSeatHorizontalEdgeReserve = 0.58f;
constexpr float kSeatVerticalEdgeReserve = 0.60f;
constexpr float kSeatCenterYRatio = 0.47f;

// 9 人桌的局部座位微调。
// 相对位置编号：人类玩家为 0，从人类位置开始顺时针依次为 1...8。
// 1/8 位于人类两侧：向下并略微向左右外侧移动。
constexpr float kNineSeatLowerSideOutwardXRatio = 0.012f;
constexpr float kNineSeatLowerSideDownYRatio = 0.045f;
// 3/6 位于左上和右上：分别向左上、右上移动。
constexpr float kNineSeatUpperCornerOutwardXRatio = 0.022f;
constexpr float kNineSeatUpperCornerUpYRatio = 0.035f;

// 玩家手牌尺寸与位置。
// 手牌首先尝试占满玩家框高度，再受最大宽度限制，避免挤入右侧文字区。
constexpr float kCardHeightToWidth = 1.406f;
constexpr float kHoleCardHeightRatio = 0.88f;
constexpr float kHoleCardMaxWidthRatio = 0.34f;
constexpr float kHoleCardXRatio = 0.025f;
constexpr float kHoleCardYRatio = 0.06f;
// 第二张牌相对第一张牌的步进；小于 1.0 会让两张牌轻微重叠。
constexpr float kHoleCardStepRatio = 0.64f;

// 玩家文字信息区的位置、宽度和字号。
// 左移 kPlayerInfoXRatio 或增大 kPlayerInfoWidthRatio 会扩大右侧文字区。
constexpr float kPlayerInfoXRatio = 0.62f;
constexpr float kPlayerInfoWidthRatio = 0.35f;
constexpr float kPlayerNameYRatio = 0.035f;
constexpr float kPlayerNameHeightRatio = 0.15f;
constexpr float kPlayerPositionYRatio = 0.205f;
constexpr float kPlayerPositionHeightRatio = 0.13f;
constexpr float kPlayerStackYRatio = 0.345f;
constexpr float kPlayerStackHeightRatio = 0.13f;
constexpr float kPlayerCommittedYRatio = 0.485f;
constexpr float kPlayerCommittedHeightRatio = 0.13f;
constexpr float kPlayerActionYRatio = 0.68f;
constexpr float kPlayerActionHeightRatio = 0.25f;
constexpr float kPlayerNameFontRatio = 0.090f;
constexpr float kPlayerDetailFontRatio = 0.078f;
constexpr float kPlayerNameFontMin = 16.0f;
constexpr float kPlayerNameFontMax = 34.0f;
constexpr float kPlayerDetailFontMin = 14.0f;
constexpr float kPlayerDetailFontMax = 28.0f;
constexpr float kPlayerFontLineHeightExtra = 3.0f;

// Dealer 圆形标记尺寸及其相对玩家框右上角的偏移。
constexpr float kDealerSizeRatio = 0.105f;
constexpr float kDealerRightOffsetRatio = 0.85f;
constexpr float kDealerTopOffsetRatio = 0.25f;

// 公共牌尺寸。宽度同时受牌桌宽度和高度约束，取两者中较小值。
constexpr float kCommunityCardWidthRatio = 0.066f;
constexpr float kCommunityCardHeightLimitRatio = 0.20f;
constexpr float kCommunityCardGapRatio = 0.14f;
// 数值越大，公共牌整体越靠上。
constexpr float kCommunityVerticalOffsetRatio = 0.68f;

// 底池徽章相对于一张公共牌的大小。
constexpr float kPotBadgeWidthRatio = 2.05f;
constexpr float kPotBadgeHeightRatio = 0.30f;
constexpr float kPotBadgeGapRatio = 0.10f;

} // namespace table_layout

namespace action_layout {

// Raise 滑动条调节参数。
constexpr float kRaiseSliderHeight = 60.0f;
constexpr float kRaiseSliderTrackHeightRatio = 0.14f;
constexpr float kRaiseSliderKnobHeightRatio = 0.40f;
// 滑动条位置到筹码数量采用幂函数，左侧提供更细的 1 筹码级调节，
// 右侧随位置上升而明显加快。数值越大，前段越精细、后段越陡峭。
constexpr float kRaiseCurveExponent = 2.25f;
// 非线性提示阶梯与滑轨等宽；每一级高度也使用上面的幂函数计算。
constexpr int kRaiseGuideSteps = 12;
constexpr float kRaiseGuideHeightRatio = 0.22f;
constexpr float kRaiseGuideGap = 1.5f;
// 每次滚轮移动约 1% 的滑动条位置；映射到筹码后始终至少变化 1。
constexpr int kRaiseWheelStepsPerRange = 100;
constexpr int kRaiseWheelMaxNotches = 5;

} // namespace action_layout

namespace motion {

constexpr float kCardDuration = 0.34f;
constexpr float kCardStagger = 0.055f;
constexpr float kCardLiftRatio = 0.085f;
constexpr float kCardFlipRadians = 1.42f;
constexpr float kCardPerspectiveRatio = 6.0f;
constexpr float kSeatHighlightDuration = 0.24f;
constexpr float kChipFlightDuration = 0.40f;
constexpr float kThinkingDuration = 0.22f;

} // namespace motion

struct UiState {
    std::string playerName = "Player";
    bool chinese = false;
    float setupScrollOffset = 0.0f;
    int playerCount = 6;
    int initialChips = 200;
    int humanPlayerIndex = 5;
    int mode = 0;
    int raiseAmount = 0;
    float raiseDragStartValue = 0.0f;
    float raiseDragWidth = 1.0f;
    int decisionPlayer = -1;
    int decisionStreet = -1;
    int decisionToCall = -1;
    bool botTaskPending = false;
    bool autoSettlementPending = false;
    // 新决策第一次操作 Raise 时强制刷新一次完整渲染缓存。
    bool raiseInteractionNeedsFullPaint = true;
    // 上一帧的游戏视图签名，用于识别会改变 UI 结构的状态切换。
    bool paintSignatureInitialized = false;
    bool paintedHasGame = false;
    ControllerState paintedControllerState = ControllerState::Setup;
    int paintedActivePlayer = -2;
    int paintedStreet = -2;
    // 动画状态只记录相邻快照的差异；Runtime 负责在两次 compose 之间插值。
    bool animationSnapshotInitialized = false;
    bool animationObservedSettledRound = false;
    std::vector<int> animationCommitted;
    std::vector<int> chipFlightAmounts;

    // 在线模式。onlineSelected 只决定设置页显示哪一组控件；
    // onlineActive 表示当前已经接管游戏画面（连接中、房间中或牌局中）。
    bool onlineSelected = false;
    bool onlineActive = false;
    bool onlineConnecting = false;
    bool onlineReconnectInFlight = false;
    bool onlineShowTable = false;
    bool onlineIntentSent = false;
    bool onlinePollRunning = false;
    int onlineIntent = 0;  // 0 none, 1 create, 2 join
    int onlineCreate = 0;  // 0 create, 1 join
    int onlineBots = 0;    // 0 no bots, 1 fill empty seats
    bool serverLocal = kDefaultLocalServer;
    std::string serverAddress = "127.0.0.1:7777";
    std::string joinCode;
    std::string onlineError;
    std::string savedToken;
    bool savedSessionLoaded = false;
    std::uint64_t onlineShownHandId = 0;
    // 在线房间/牌桌的座位和按钮会随消息整体重排。Android 上只做增量
    // 重绘会留下旧座位和旧点击区域，因此每次远端状态更新强制全量重绘。
    std::uint64_t onlinePaintedGeneration = 0;
    int onlineFullPaintFrames = 0;
    std::chrono::steady_clock::time_point nextReconnectAt{};

    // 本机局域网宿主。localHostActive 表示 UI 已把当前在线会话
    // 绑定到这个进程内 server；实际监听状态以 LocalHost::running() 为准。
    std::unique_ptr<holdem::gui::LocalHost> localHost;
    bool localHostActive = false;
    std::vector<std::string> localHostAddresses;
    std::chrono::steady_clock::time_point localHostAddressRefreshAt{};
};

GameController controller;
holdem::client::RemoteSession remote;
UiState state;
holdem::client::RoomReadyFile demoReadyFile;

// Keep these implementation sections in this translation unit because UI
// callbacks share the private state above. The split keeps each concern easy
// to navigate without expanding the internal interface.
#include "app_online_lifecycle.inc"
#include "app_setup_support.inc"
#include "app_setup_view.inc"
#include "app_online_view.inc"
#include "app_table_view.inc"
#include "app_game_controls.inc"

} // namespace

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
    if (state.localHostActive) {
        refreshLocalHostAddresses();
        if (!localHostRunning()) {
            // server 意外退出时不能继续显示“房间中”，回到设置页并清理连接。
            leaveOnline(true);
        }
    }
    if (state.onlineActive) {
        const holdem::client::RemoteView onlineView = remote.snapshot();
        if (onlineView.generation != state.onlinePaintedGeneration) {
            state.onlinePaintedGeneration = onlineView.generation;
            // EUI 的 retained layer 在重建后需要下一帧才能稳定；一次
            // full paint 可能仍留下旧座位卡片，连续几帧强制重绘。
            state.onlineFullPaintFrames = 4;
        }
        if (state.onlineFullPaintFrames > 0) {
            --state.onlineFullPaintFrames;
            app::detail::requestFullPaint();
        }
    }
    if (state.onlineActive) ensureOnlineProgress();

    ControllerView view = activeFrontend().view();
    if (!state.onlineActive) {
        settleEndedRoundIfNeeded(view);
        view = activeFrontend().view();
    }
    updateAnimationSnapshot(view);
    requestFullPaintForViewTransition(view);

    if (state.onlineActive) {
        const holdem::client::RemoteView remoteView = remote.snapshot();
        const bool inHand = remoteView.room.has_value()
            && remoteView.room->phase == holdem::protocol::RoomPhase::InHand;
        const bool settled = remoteView.room.has_value()
            && remoteView.room->phase == holdem::protocol::RoomPhase::Settled;
        const std::uint64_t handId = remoteView.table.has_value()
            ? remoteView.table->meta.handId : 0;
        if (inHand && handId != 0 && handId != state.onlineShownHandId) {
            // 新的一手开始时自动切回牌桌；同一手内允许玩家回到房间页。
            state.onlineShownHandId = handId;
            state.onlineShowTable = true;
            app::detail::requestFullPaint();
        }
        const bool showTable = remoteView.table.has_value()
            && state.onlineShowTable && (inHand || settled);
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

} // namespace app
