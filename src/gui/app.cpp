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

std::string settingsFilePath() {
    const char* path = std::getenv("HOLDEM_SETTINGS_FILE");
    return path != nullptr && *path != '\0' ? path : "holdem_settings.txt";
}

void loadLanguage() {
    static bool loaded = false;
    if (loaded) return;
    loaded = true;

    bool explicitLanguage = false;
    if (const char* value = std::getenv("BOT_OR_FOLD_LANG")) {
        const std::string lang(value);
        if (lang == "zh" || lang == "zh-CN" || lang == "chinese") {
            state.chinese = true;
            explicitLanguage = true;
        } else if (lang == "en" || lang == "english") {
            state.chinese = false;
            explicitLanguage = true;
        }
    }

    if (!explicitLanguage) {
        std::ifstream in(settingsFilePath());
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line == "language=zh" || line == "language=zh-CN") {
                state.chinese = true;
                explicitLanguage = true;
            } else if (line == "language=en") {
                state.chinese = false;
                explicitLanguage = true;
            }
        }
    }

    if (!explicitLanguage) {
        const std::string language = holdem::gui::systemLanguageCode();
        state.chinese = language.rfind("zh", 0) == 0;
    }
}

void saveLanguage() {
    std::ofstream out(settingsFilePath(), std::ios::trunc);
    if (!out) return;
    out << "language=" << (state.chinese ? "zh" : "en") << '\n';
}

std::string tr(const std::string& english, const std::string& chinese) {
    return state.chinese ? chinese : english;
}

void text(eui::Ui& ui, const std::string& id, const std::string& value,
          float width, float height, float fontSize,
          const eui::Color& color = kText,
          eui::HorizontalAlign align = eui::HorizontalAlign::Left) {
    ui.text(id)
        .size(width, height)
        .text(value)
        .fontSize(fontSize)
        .lineHeight(fontSize + 4.0f)
        .color(color)
        .horizontalAlign(align)
        .verticalAlign(eui::VerticalAlign::Center)
        .build();
}

IGameFrontend& activeFrontend() {
    return state.onlineActive
        ? static_cast<IGameFrontend&>(remote)
        : static_cast<IGameFrontend&>(controller);
}

bool localHostRunning() {
    return state.localHostActive && state.localHost
        && state.localHost->running();
}

void refreshLocalHostAddresses() {
    if (!state.localHostActive || !state.localHost) return;
    const auto now = std::chrono::steady_clock::now();
    if (now < state.localHostAddressRefreshAt) return;
    state.localHostAddressRefreshAt = now + std::chrono::seconds(1);
    state.localHostAddresses = state.localHost->addresses();
}

std::string localHostAddressText() {
    if (!state.localHostActive || !state.localHost) return {};
    const std::uint16_t port = state.localHost->port();
    const std::string suffix = ":" + std::to_string(port != 0 ? port : 7777);

    std::string result;
    const std::size_t count = std::min<std::size_t>(
        state.localHostAddresses.size(), 2);
    for (std::size_t i = 0; i < count; ++i) {
        if (!result.empty()) result += ", ";
        result += state.localHostAddresses[i] + suffix;
    }
    if (count == 0) result = "127.0.0.1" + suffix;
    if (state.localHostAddresses.size() > count) result += ", ...";
    return result;
}

void stopLocalHost() {
    if (state.localHost) state.localHost->stop();
    state.localHostActive = false;
    state.localHostAddresses.clear();
}

bool parseServerAddress(const std::string& address, std::string& host,
                        std::uint16_t& port) {
    const std::size_t colon = address.rfind(':');
    host = colon == std::string::npos ? address : address.substr(0, colon);
    if (host.empty()) return false;
    if (colon == std::string::npos) {
        port = 7777;
        return true;
    }
    int parsed = 0;
    bool anyDigit = false;
    for (std::size_t i = colon + 1; i < address.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(address[i]);
        if (!std::isdigit(ch)) return false;
        anyDigit = true;
        parsed = parsed * 10 + static_cast<int>(ch - '0');
        if (parsed > 65535) return false;
    }
    if (!anyDigit || parsed < 1) return false;
    port = static_cast<std::uint16_t>(parsed);
    return true;
}

std::string trimmed(std::string value) {
    const auto notSpace = [](unsigned char ch) { return std::isspace(ch) == 0; };
    value.erase(value.begin(),
                std::find_if(value.begin(), value.end(), notSpace));
    value.erase(std::find_if(value.rbegin(), value.rend(), notSpace).base(),
                value.end());
    return value;
}

const holdem::protocol::RoomSeat* ownRoomSeat(const holdem::client::RemoteView& view) {
    if (!view.room.has_value()) return nullptr;
    for (const holdem::protocol::RoomSeat& seat : view.room->seats) {
        if (seat.playerId == view.playerId) return &seat;
    }
    return nullptr;
}

bool isRoomOwner(const holdem::client::RemoteView& view) {
    return view.room.has_value() && view.room->ownerId == view.playerId;
}

bool roomCanStart(const holdem::protocol::RoomState& room) {
    // 房主必须入座并准备；其他未准备/未入座的成员会在开局时被移除，
    // 因此只需要计算已准备且已连接的真人数量。
    const holdem::protocol::RoomSeat* owner = nullptr;
    int readyHumans = 0;
    for (const holdem::protocol::RoomSeat& seat : room.seats) {
        if (seat.playerId == room.ownerId) owner = &seat;
        if (seat.isBot || seat.sittingOut) continue;
        if (seat.connected && seat.ready) ++readyHumans;
    }
    if (owner == nullptr || !owner->connected || !owner->ready
        || owner->sittingOut) {
        return false;
    }
    return readyHumans >= 2;
}

std::string roomPhaseText(holdem::protocol::RoomPhase phase) {
    switch (phase) {
    case holdem::protocol::RoomPhase::Waiting: return tr("Waiting", "等待中");
    case holdem::protocol::RoomPhase::InHand: return tr("Hand in progress", "牌局进行中");
    case holdem::protocol::RoomPhase::Settled: return tr("Hand settled", "已结算");
    case holdem::protocol::RoomPhase::Closed: return tr("Room closed", "房间已关闭");
    }
    return tr("Unknown", "未知");
}

const char* sessionFilePath() {
    const char* path = std::getenv("HOLDEM_SESSION_FILE");
    return path != nullptr && *path != '\0' ? path : "holdem_session.txt";
}

void saveSavedSession() {
    if (state.savedToken.empty()) return;
    std::ofstream out(sessionFilePath(), std::ios::trunc);
    if (!out) return;
    out << "server=" << state.serverAddress << '\n';
    out << "name=" << state.playerName << '\n';
    out << "token=" << state.savedToken << '\n';
    out.close();
#if !defined(_WIN32)
    std::error_code error;
    std::filesystem::permissions(
        sessionFilePath(),
        std::filesystem::perms::owner_read
            | std::filesystem::perms::owner_write,
        std::filesystem::perm_options::replace, error);
#endif
}

void clearSavedSession() {
    state.savedToken.clear();
    std::remove(sessionFilePath());
}

void applyDemoEnvironment() {
    static bool applied = false;
    if (applied) return;
    applied = true;
    if (const char* value = std::getenv("BOT_OR_FOLD_ONLINE")) {
        if (std::string(value) == "1" || std::string(value) == "true") {
            state.onlineSelected = true;
        }
    }
    if (const char* value = std::getenv("BOT_OR_FOLD_SERVER")) {
        state.serverAddress = value;
        state.serverLocal = false;
    }
    if (const char* value = std::getenv("BOT_OR_FOLD_NAME")) {
        state.playerName = value;
    }
    if (const char* value = std::getenv("BOT_OR_FOLD_ROOM")) {
        state.onlineSelected = true;
        state.serverLocal = false;
        state.onlineCreate = 1;
        state.joinCode = value;
    }
    if (const char* value = std::getenv("BOT_OR_FOLD_LOCAL")) {
        state.serverLocal = std::string(value) == "1";
    }
    if (const char* value = std::getenv("BOT_OR_FOLD_AUTO_ROOM")) {
        const std::string action(value);
        if (action == "create" || action == "join") {
            state.onlineSelected = true;
            state.onlineCreate = action == "create" ? 0 : 1;
            state.playerCount = 9;
            state.onlineBots = 0;
        }
    }
}

void loadSavedSession() {
    if (state.savedSessionLoaded) return;
    state.savedSessionLoaded = true;
    std::ifstream in(sessionFilePath());
    if (!in) return;
    std::string line;
    std::string server;
    std::string name;
    std::string token;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 1);
        if (key == "server") server = value;
        else if (key == "name") name = value;
        else if (key == "token") token = value;
    }
    if (token.empty()) return;
    state.savedToken = token;
    if (!server.empty()) state.serverAddress = server;
    if (!name.empty()) state.playerName = name;
    state.onlineSelected = true;
    // 保存的 token 一定属于某个远程服务器；不能按本机宿主恢复。
    state.serverLocal = false;
}

void persistSessionIfNeeded(const holdem::client::RemoteView& view) {
    // 本机宿主的回环会话只在 server 存活期间有效，进程重启后无法恢复。
    if (state.localHostActive) return;
    if (view.sessionToken.empty()) return;
    if (view.sessionToken == state.savedToken) return;
    state.savedToken = view.sessionToken;
    saveSavedSession();
}

void pollRemoteLoop();

void startOnlinePolling() {
    if (state.onlinePollRunning || !state.onlineActive) return;
    state.onlinePollRunning = true;
    pollRemoteLoop();
}

void pollRemoteLoop() {
    if (!state.onlineActive) {
        state.onlinePollRunning = false;
        return;
    }
    const bool accepted = app::async::restart(
        "holdem.online.poll",
        [] { remote.waitForChange(std::chrono::milliseconds(100)); },
        [](const app::async::Result<void>&) {
            if (!state.onlineActive) {
                state.onlinePollRunning = false;
                return;
            }
            app::requestUpdate();
            pollRemoteLoop();
        });
    if (!accepted) state.onlinePollRunning = false;
}

void leaveOnline(bool clearSession) {
    const bool wasLocalHost = state.localHostActive;
    state.onlineActive = false;
    state.onlineConnecting = false;
    state.onlineReconnectInFlight = false;
    state.onlineShowTable = false;
    state.onlineShownHandId = 0;
    state.onlineIntent = 0;
    state.onlineIntentSent = false;
    state.onlinePollRunning = false;
    state.onlineError.clear();
    app::async::cancel("holdem.online.connect");
    app::async::cancel("holdem.online.reconnect");
    app::async::cancel("holdem.online.poll");
    remote.close();
    if (wasLocalHost) {
        stopLocalHost();
        // 宿主会话结束后回环地址不再有效，避免下次启动显示“恢复会话”。
        clearSession = true;
        state.serverAddress = "127.0.0.1:7777";
    }
    if (clearSession) clearSavedSession();
    holdem::gui::requestPresentation(
        holdem::gui::Presentation::Setup, kSetupWidth, kSetupHeight);
    app::requestUpdate();
}

void scheduleOnlineReconnect() {
    if (!state.onlineActive || state.onlineConnecting
        || state.onlineReconnectInFlight) {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now < state.nextReconnectAt) return;
    const holdem::client::RemoteView view = remote.snapshot();
    if (view.sessionToken.empty()) return;

    std::string host;
    std::uint16_t port = 0;
    if (!parseServerAddress(trimmed(state.serverAddress), host, port)) return;

    state.onlineReconnectInFlight = true;
    state.nextReconnectAt = now + std::chrono::seconds(2);
    const std::string token = view.sessionToken;
    const bool accepted = app::async::restart(
        "holdem.online.reconnect",
        [host, port, token]() -> app::async::Result<void> {
            std::string error;
            if (!remote.connect(host, port, &error)) {
                return app::async::failure<void>(
                    error.empty() ? tr("reconnect failed", "重连失败") : error);
            }
            if (!remote.sendResume(token)) {
                return app::async::failure<void>(tr("failed to send resume", "发送恢复会话请求失败"));
            }
            return app::async::success();
        },
        [](const app::async::Result<void>& result) {
            if (!state.onlineActive) return;
            state.onlineReconnectInFlight = false;
            if (!result.ok) {
                state.onlineError = result.error;
                state.nextReconnectAt =
                    std::chrono::steady_clock::now() + std::chrono::seconds(2);
            }
            app::requestUpdate();
        });
    if (!accepted) state.onlineReconnectInFlight = false;
}

void ensureOnlineProgress() {
    if (!state.onlineActive) return;
    const holdem::client::RemoteView view = remote.snapshot();
    persistSessionIfNeeded(view);
    demoReadyFile.notify(view);
    // 只有确认已经进入房间后才消费 create/join 意图。连接中可能仍缓存
    // 上一个会话的房间，不能据此取消本次建房/加入请求。
    if (view.phase == holdem::client::SessionPhase::InRoom
        || view.phase == holdem::client::SessionPhase::InHand) {
        state.onlineIntent = 0;
        state.onlineIntentSent = false;
    }

    if (view.phase == holdem::client::SessionPhase::Disconnected) {
        if (!view.sessionToken.empty()) {
            scheduleOnlineReconnect();
        }
        return;
    }

    if (!view.room.has_value() && view.lastError.has_value()) {
        state.onlineError = view.lastError->message;
        state.onlineIntent = 0;
        state.onlineIntentSent = false;
        if (view.lastError->code == holdem::protocol::ErrorCode::Unauthorized) {
            clearSavedSession();
        }
    }

    if (state.onlineIntent != 0 && !state.onlineIntentSent
        && view.phase == holdem::client::SessionPhase::Lobby) {
        state.onlineIntentSent = true;
        bool sent = false;
        if (state.onlineIntent == 1) {
            holdem::protocol::RoomConfig config;
            config.mode = state.mode == 0 ? GameMode::Standard : GameMode::ShortDeck;
            config.maxSeats = state.playerCount;
            config.startingChips = state.initialChips;
            config.fillWithBots = state.onlineBots == 1;
            sent = remote.createRoom(config);
        } else {
            const std::string code = trimmed(state.joinCode);
            sent = !code.empty() && remote.joinRoom(code);
        }
        if (!sent) {
            state.onlineError = state.onlineIntent == 1
                ? tr("Failed to send create_room.", "发送建房请求失败。")
                : tr("Please enter a room code.", "请输入房间码。");
            state.onlineIntent = 0;
            state.onlineIntentSent = false;
        }
    }
}

bool startLocalHostForOnline();

void beginOnline() {
    if (state.onlineConnecting) return;
    state.onlineError.clear();
    // 本地加入复用已有服务器，不能另起服务器或覆盖加入意图。
    state.onlineIntent = state.onlineCreate == 0 ? 1 : 2;
    state.onlineIntentSent = false;
    state.onlineShowTable = false;
    state.onlineShownHandId = 0;

    if (state.onlineActive) {
        ensureOnlineProgress();
        app::requestUpdate();
        return;
    }

    if (holdem::gui::startsLocalServer(state.serverLocal, state.onlineCreate == 0)
        && !startLocalHostForOnline()) return;

    std::string host;
    std::uint16_t port = 0;
    if (!parseServerAddress(trimmed(state.serverAddress), host, port)) {
        state.onlineError = tr("Server must be HOST or HOST:PORT.", "服务器地址格式应为 主机 或 主机:端口。");
        if (state.serverLocal) stopLocalHost();
        return;
    }

    state.onlineActive = true;
    state.onlineConnecting = true;
    // 在线房间/牌桌使用固定横屏布局。提前在等待页完成方向切换，
    // 避免进入房间后才旋转，EUI 的 retained layer 会在旋转时留下
    // 旧座位卡片，造成桌面缩到左上角或玩家框重复/缺失。
    holdem::gui::requestPresentation(
        holdem::gui::Presentation::Game, kTableWidth, kTableHeight);
    state.nextReconnectAt = std::chrono::steady_clock::now();
    startOnlinePolling();
    const std::string name =
        state.playerName.empty() ? std::string(tr("Player", "玩家")) : state.playerName;
    const bool accepted = app::async::restart(
        "holdem.online.connect",
        [host, port, name]() -> app::async::Result<void> {
            std::string error;
            if (!remote.connect(host, port, &error)) {
                return app::async::failure<void>(
                    error.empty() ? tr("connect failed", "连接失败") : error);
            }
            if (!remote.sendHello(name)) {
                return app::async::failure<void>(tr("failed to send hello", "发送握手请求失败"));
            }
            return app::async::success();
        },
        [](const app::async::Result<void>& result) {
            if (!state.onlineActive) return;
            state.onlineConnecting = false;
            if (!result.ok) {
                state.onlineError = result.error;
                state.onlineIntent = 0;
                state.onlineIntentSent = false;
                remote.close();
                if (state.localHostActive) stopLocalHost();
            }
            app::requestUpdate();
        });
    if (!accepted) {
        state.onlineConnecting = false;
        state.onlineError = tr("Failed to start the connection task.", "连接任务启动失败。");
        if (state.localHostActive) stopLocalHost();
    }
    app::requestUpdate();
}

bool startLocalHostForOnline() {
    if (!state.localHost) {
        state.localHost = std::make_unique<holdem::gui::LocalHost>();
    }

    if (!state.localHost->running()) {
        std::string error;
        if (!state.localHost->start(7777, &error)) {
            state.onlineError = tr("Failed to start local host: ", "本地服务器启动失败：") + error;
            state.localHostActive = false;
            return false;
        }
    }

    state.localHostActive = true;
    state.localHostAddresses = state.localHost->addresses();
    state.localHostAddressRefreshAt =
        std::chrono::steady_clock::now() + std::chrono::seconds(1);
    state.serverAddress = "127.0.0.1:"
        + std::to_string(state.localHost->port());
    state.onlineSelected = true;
    state.onlineCreate = 0;
    clearSavedSession();
    return true;
}

void beginOnlineResume() {
    if (state.onlineConnecting || state.savedToken.empty()
        || state.serverLocal) {
        return;
    }
    std::string host;
    std::uint16_t port = 0;
    if (!parseServerAddress(trimmed(state.serverAddress), host, port)) {
        state.onlineError = tr("Server must be HOST or HOST:PORT.", "服务器地址格式应为 主机 或 主机:端口。");
        return;
    }

    state.onlineError.clear();
    state.onlineIntent = 0;
    state.onlineIntentSent = false;
    state.onlineShowTable = false;
    state.onlineShownHandId = 0;
    state.onlineActive = true;
    state.onlineConnecting = true;
    holdem::gui::requestPresentation(
        holdem::gui::Presentation::Game, kTableWidth, kTableHeight);
    state.nextReconnectAt = std::chrono::steady_clock::now();
    startOnlinePolling();
    const std::string token = state.savedToken;
    const bool accepted = app::async::restart(
        "holdem.online.connect",
        [host, port, token]() -> app::async::Result<void> {
            std::string error;
            if (!remote.connect(host, port, &error)) {
                return app::async::failure<void>(
                    error.empty() ? tr("connect failed", "连接失败") : error);
            }
            if (!remote.sendResume(token)) {
                return app::async::failure<void>(tr("failed to send resume", "发送恢复会话请求失败"));
            }
            return app::async::success();
        },
        [](const app::async::Result<void>& result) {
            if (!state.onlineActive) return;
            state.onlineConnecting = false;
            if (!result.ok) {
                state.onlineError = result.error;
                remote.close();
            }
            app::requestUpdate();
        });
    if (!accepted) {
        state.onlineConnecting = false;
        state.onlineError = tr("Failed to start the connection task.", "连接任务启动失败。");
    }
    app::requestUpdate();
}

void textAt(eui::Ui& ui, const std::string& id, const std::string& value,
            float x, float y, float width, float height, float fontSize,
            const eui::Color& color = kText,
            eui::HorizontalAlign align = eui::HorizontalAlign::Left) {
    ui.text(id)
        .position(x, y)
        .size(width, height)
        .text(value)
        .fontSize(fontSize)
        .lineHeight(fontSize + 4.0f)
        .color(color)
        .horizontalAlign(align)
        .verticalAlign(eui::VerticalAlign::Center)
        .build();
}

std::string selectedPositionName() {
    const Position positions(state.playerCount, state.playerCount - 1);
    return holdem::cli::positionText(positions[state.humanPlayerIndex], state.chinese);
}

std::string verticalWord(const std::string& word) {
    std::string result;
    std::size_t i = 0;
    while (i < word.size()) {
        const std::size_t start = i;
        (void)holdem::cli::decodeCodepoint(word, i);
        if (!result.empty()) result.push_back('\n');
        result.append(word, start, i - start);
    }
    return result;
}

// 座位卡空间很紧，中文/长英文标签不能依靠固定字号硬塞。
// 先用当前字号测量，再按可用宽度缩小，保证不越出信息框。
float fitTextFont(const std::string& text, float maxWidth,
                  float desired, float minimum) {
    if (text.empty() || maxWidth <= 0.0f) return desired;
    const float measured = core::TextPrimitive::measureTextWidth(
        text, {}, desired, 400);
    if (measured <= maxWidth || measured <= 0.0f) return desired;
    return std::max(minimum, desired * maxWidth / measured);
}

// 按钮文字优先顶满高度，再按按钮可用宽度收缩，避免中文长标签越界。
float buttonFontFor(const std::string& text, float width, float height) {
    const float horizontalPadding = std::min(12.0f, width * 0.08f);
    const float maxByHeight = std::max(14.0f, height * 0.72f);
    return fitTextFont(text, std::max(1.0f, width - horizontalPadding),
                       maxByHeight, 12.0f);
}

bool hasAction(const DecisionRequest& decision, ACTION action) {
    return std::find(decision.legalActions.begin(), decision.legalActions.end(), action)
        != decision.legalActions.end();
}

std::string actionLabel(const PlayerSnapshot& player) {
    if (player.folded) return tr("Folded", "已弃牌");
    if (!player.hasLastAction) return player.allIn ? tr("All-in", "全下") : tr("Waiting", "等待");
    if (player.lastAction.act == CALL && player.lastAction.betAmount == 0)
        return tr("Check", "过牌");

    std::string label = holdem::cli::actionText(player.lastAction.act, state.chinese);
    if (player.lastAction.act != FOLD)
        label += " " + std::to_string(player.lastAction.betAmount);
    if (player.allIn) label += tr(" / All-in", " / 全下");
    return label;
}

struct SeatBottomText {
    std::string primary;
    std::string secondary;
};

SeatBottomText seatBottomText(const PlayerSnapshot& player, bool showCards) {
    if (!showCards) return {actionLabel(player), {}};
    if (!player.handType.has_value()) return {tr("Hand unavailable", "暂无牌型"), {}};
    return {holdem::cli::handTypeText(*player.handType, state.chinese), {}};
}

bool isRoundWinner(const RoundResult& result, int playerIndex) {
    for (const PotResult& pot : result.pots) {
        if (std::find(pot.winners.begin(), pot.winners.end(), playerIndex)
                != pot.winners.end()) {
            return true;
        }
        for (const PlayerAward& award : pot.awards) {
            if (award.playerIndex == playerIndex && award.amount > 0) return true;
        }
    }
    return false;
}

std::string roundWinnersText(const RoundResult& result,
                             const std::vector<PlayerSnapshot>& players) {
    std::string summary;
    for (const PotResult& pot : result.pots) {
        for (const PlayerAward& award : pot.awards) {
            if (award.amount <= 0) continue;
            if (!summary.empty()) summary += "   ";
            if (award.playerIndex >= 0
                && award.playerIndex < static_cast<int>(players.size())) {
                summary += players[static_cast<size_t>(award.playerIndex)].name;
            } else {
                summary += tr("Player ", "玩家 ") + std::to_string(award.playerIndex + 1);
            }
            summary += "  +" + std::to_string(award.amount);
        }
    }
    return summary.empty() ? tr("No award information", "暂无奖励信息") : summary;
}

std::string cardSource(const CardSnapshot& card) {
    if (!card.visible || card.rank < 0 || card.suit < 0)
        return "assets/pokers/back.png";
    return "assets/pokers/" + std::to_string(card.rank * 4 + card.suit) + ".png";
}

void composeCard(eui::Ui& ui, const std::string& id, const CardSnapshot* card,
                 float x, float y, float width, float height,
                 bool faceDownWhenMissing = false, bool suppressed = false,
                 float transitionDelay = 0.0f) {
    const bool hasCard = card != nullptr;
    const bool hasFaceData = hasCard && card->visible
        && card->rank >= 0 && card->suit >= 0;
    const bool faceVisible = !suppressed && hasFaceData;
    const bool backVisible = !suppressed
        && ((hasCard && !faceVisible) || (!hasCard && faceDownWhenMissing));
    const bool placeholderVisible = !suppressed && !hasCard && !faceDownWhenMissing;
    const float lift = height * motion::kCardLiftRatio;
    const float perspective = std::max(240.0f, width * motion::kCardPerspectiveRatio);
    const core::Transition cardTransition = core::Transition::make(
            motion::kCardDuration, core::Ease::OutCubic)
        .delay(transitionDelay)
        .animate(core::AnimProperty::Opacity | core::AnimProperty::Transform);

    // 容器及三层子元素始终使用稳定 ID。占位牌、牌背和牌面只改变
    // opacity/transform，Runtime 因而可以跨 compose 正确完成发牌和翻牌。
    ui.stack(id)
        .position(x, y).size(width, height)
        .content([&] {
            ui.rect(id + ".placeholder")
                .size(width, height)
                .color({0.02f, 0.16f, 0.09f, 0.54f})
                .radius(5.0f).border(1.0f, {0.42f, 0.62f, 0.50f, 0.65f})
                .opacity(placeholderVisible ? 1.0f : 0.0f)
                .transition(cardTransition).build();

            ui.image(id + ".back")
                .size(width, height).source("assets/pokers/back.png")
                .contain().radius(5.0f)
                .opacity(backVisible ? 1.0f : 0.0f)
                .rotateY(faceVisible ? motion::kCardFlipRadians : 0.0f)
                .perspective(perspective).transformOrigin(0.5f, 0.5f)
                .transition(cardTransition).build();

            ui.image(id + ".face")
                .size(width, height)
                .source(hasFaceData ? cardSource(*card) : "assets/pokers/back.png")
                .contain().radius(5.0f)
                .opacity(faceVisible ? 1.0f : 0.0f)
                .translateY(faceVisible ? 0.0f : -lift)
                .rotateY(faceVisible ? 0.0f : -motion::kCardFlipRadians)
                .perspective(perspective).transformOrigin(0.5f, 0.5f)
                .transition(cardTransition).build();
        }).build();
}

void syncRaiseAmount(const ControllerView& view) {
    if (!view.hasGame || view.table.roundEnded) return;
    const DecisionRequest& decision = view.table.decision;
    const bool changed = state.decisionPlayer != decision.playerIndex
        || state.decisionStreet != view.table.stateCode
        || state.decisionToCall != decision.chipsToCall;
    if (!changed) return;

    state.decisionPlayer = decision.playerIndex;
    state.decisionStreet = view.table.stateCode;
    state.decisionToCall = decision.chipsToCall;
    state.raiseAmount = decision.minRaise > 0 ? decision.minRaise : 0;
    state.raiseInteractionNeedsFullPaint = true;
}

void requestFullPaintForViewTransition(const ControllerView& view) {
    const int activePlayer = view.hasGame ? view.table.activePlayerIndex : -1;
    const int street = view.hasGame ? view.table.stateCode : -1;
    const bool changed = !state.paintSignatureInitialized
        || state.paintedHasGame != view.hasGame
        || state.paintedControllerState != view.state
        || state.paintedActivePlayer != activePlayer
        || state.paintedStreet != street;
    if (!changed) return;

    state.paintSignatureInitialized = true;
    state.paintedHasGame = view.hasGame;
    state.paintedControllerState = view.state;
    state.paintedActivePlayer = activePlayer;
    state.paintedStreet = street;
    app::detail::requestFullPaint();
}

void requestFirstRaiseInteractionFullPaint() {
    if (!state.raiseInteractionNeedsFullPaint) return;
    state.raiseInteractionNeedsFullPaint = false;
    app::detail::requestFullPaint();
}

void updateAnimationSnapshot(const ControllerView& view) {
    if (!view.hasGame) {
        state.animationSnapshotInitialized = false;
        state.animationCommitted.clear();
        state.chipFlightAmounts.clear();
        return;
    }

    const size_t playerCount = view.table.players.size();
    const bool newRound = state.animationSnapshotInitialized
        && state.animationObservedSettledRound && !view.table.roundSettled;
    const bool reset = !state.animationSnapshotInitialized
        || state.animationCommitted.size() != playerCount || newRound;

    if (reset) {
        state.animationCommitted.resize(playerCount);
        state.chipFlightAmounts.assign(playerCount, 0);
        for (size_t i = 0; i < playerCount; ++i)
            state.animationCommitted[i] = view.table.players[i].committed;
        state.animationSnapshotInitialized = true;
    } else {
        if (state.chipFlightAmounts.size() != playerCount)
            state.chipFlightAmounts.assign(playerCount, 0);
        for (size_t i = 0; i < playerCount; ++i) {
            const int committed = view.table.players[i].committed;
            if (committed > state.animationCommitted[i])
                state.chipFlightAmounts[i] = committed - state.animationCommitted[i];
            state.animationCommitted[i] = committed;
        }
    }
    state.animationObservedSettledRound = view.table.roundSettled;
}

void scheduleBot(const ControllerView& view) {
    if (state.onlineActive) return;
    if (view.state != ControllerState::BotThinking || state.botTaskPending) return;

    state.botTaskPending = true;
    const bool accepted = app::async::restart(
        "holdem.bot.advance",
        [] { return controller.advanceBot(); },
        [](const app::async::Result<bool>&) { state.botTaskPending = false; });
    if (!accepted) state.botTaskPending = false;
}

void settleEndedRoundIfNeeded(const ControllerView& view) {
    // 在线模式的结算完全由服务端完成，客户端不再调用 settleRound()。
    if (state.onlineActive) return;
    if (!view.hasGame || view.state == ControllerState::Error
        || !view.table.roundEnded || view.table.roundSettled
        || state.autoSettlementPending) {
        return;
    }

    state.autoSettlementPending = true;
    const bool settled = controller.settleRound();
    state.autoSettlementPending = false;
    if (settled) {
        // settleRound() publishes a new view; schedule the next frame so the
        // table immediately shows all cards and the winner highlight.
        app::detail::requestFullPaint();
        app::requestUpdate();
    }
}

struct SetupMetrics {
    float scale = 1.0f;
    float padding = 24.0f;
    float gap = 14.0f;
    float rowHeight = 48.0f;
    float controlHeight = 42.0f;
    float labelFont = 16.0f;
    float controlFont = 17.0f;
    float titleFont = 32.0f;
    float subtitleFont = 16.0f;
    float hintFont = 14.0f;
    float buttonFont = 18.0f;
};

SetupMetrics setupMetrics(const eui::Screen& screen, bool twoColumns,
                          bool hasResume, float shrink = 1.0f) {
    const float minimumDimension = std::min(screen.width, screen.height);
    const float baseScale = std::clamp(minimumDimension / 600.0f, 0.92f, 1.22f);
    // 设置页的主要约束是窗口高度：窗口较矮时按比例压缩行高、间距和字号，
    // 保证所有字段与操作按钮都能一次显示完整，而不是依赖滚动或裁切。
    // 宽屏矮窗口使用双栏表单后，纵向压力减半，因此允许更大的字号。
    const float heightBudget = screen.height + (twoColumns ? 300.0f : 0.0f)
        - (hasResume ? 44.0f : 0.0f);
    const float heightFactor = std::clamp(heightBudget / 900.0f, 0.55f, 1.0f);
    SetupMetrics metrics;
    metrics.scale = std::clamp(baseScale * heightFactor * shrink, 0.50f, 1.22f);
    metrics.padding = std::clamp(20.0f * metrics.scale, 9.0f, 26.0f);
    metrics.gap = std::clamp(10.0f * metrics.scale, 4.0f, 13.0f);
    metrics.rowHeight = std::clamp(52.0f * metrics.scale, 32.0f, 64.0f);
    metrics.controlHeight = std::clamp(48.0f * metrics.scale, 29.0f, 60.0f);
    metrics.labelFont = std::clamp(20.0f * metrics.scale, 11.0f, 26.0f);
    metrics.controlFont = std::clamp(21.0f * metrics.scale, 12.0f, 27.0f);
    metrics.titleFont = std::clamp(40.0f * metrics.scale, 22.0f, 50.0f);
    metrics.subtitleFont = std::clamp(20.0f * metrics.scale, 11.0f, 25.0f);
    metrics.hintFont = std::clamp(17.0f * metrics.scale, 9.0f, 22.0f);
    metrics.buttonFont = std::clamp(26.0f * metrics.scale, 14.0f, 34.0f);
    return metrics;
}

void setupRow(eui::Ui& ui, const SetupMetrics& metrics,
              const std::string& id, const std::string& label,
              float width, const std::function<void(float)>& composeControl) {
    if (width < 430.0f * metrics.scale) {
        ui.column(id)
            .size(width, metrics.controlHeight + 28.0f + metrics.gap)
            .gap(metrics.gap * 0.35f)
            .content([&] {
                text(ui, id + ".label", label, width, 26.0f * metrics.scale,
                     metrics.labelFont, kMuted);
                composeControl(width);
            })
            .build();
        return;
    }

    const float labelWidth = std::clamp(width * 0.30f,
                                        126.0f * metrics.scale,
                                        190.0f * metrics.scale);
    const float controlWidth = std::max(0.0f, width - labelWidth - metrics.gap);
    ui.row(id)
        .size(width, metrics.rowHeight)
        .gap(metrics.gap)
        .alignItems(eui::Align::CENTER)
        .content([&] {
            text(ui, id + ".label", label, labelWidth, metrics.rowHeight,
                 metrics.labelFont, kMuted);
            composeControl(controlWidth);
        })
        .build();
}

void composePositionSelector(eui::Ui& ui, const SetupMetrics& metrics, float width) {
    const float buttonWidth = std::clamp(52.0f * metrics.scale, 48.0f, 70.0f);
    const float gap = std::clamp(8.0f * metrics.scale, 6.0f, 10.0f);
    const float labelWidth = std::max(0.0f, width - buttonWidth * 2.0f - gap * 2.0f);
    ui.row("setup.position.selector")
        .size(width, metrics.controlHeight).gap(gap).alignItems(eui::Align::CENTER)
        .content([&] {
            components::button(ui, "setup.position.previous")
                .size(buttonWidth, metrics.controlHeight).text("<").fontSize(metrics.buttonFont)
                .radius(6.0f)
                .colors(kSurfaceRaised, kBorder, kSurface)
                .onClick([] {
                    state.humanPlayerIndex = (state.humanPlayerIndex + state.playerCount - 1)
                        % state.playerCount;
                }).build();
            ui.stack("setup.position.name")
                .size(labelWidth, metrics.controlHeight).content([&] {
                    ui.rect("setup.position.name.bg")
                        .size(labelWidth, metrics.controlHeight).color(kBackground)
                        .radius(6.0f).border(1.0f, kBorder).build();
                    text(ui, "setup.position.name.text", selectedPositionName(),
                         labelWidth, metrics.controlHeight, metrics.controlFont, kText,
                         eui::HorizontalAlign::Center);
                }).build();
            components::button(ui, "setup.position.next")
                .size(buttonWidth, metrics.controlHeight).text(">").fontSize(metrics.buttonFont)
                .radius(6.0f)
                .colors(kSurfaceRaised, kBorder, kSurface)
                .onClick([] {
                    state.humanPlayerIndex = (state.humanPlayerIndex + 1) % state.playerCount;
                }).build();
        }).build();
}

float setupRowHeight(const SetupMetrics& metrics, float width) {
    if (width < 430.0f * metrics.scale) {
        return metrics.controlHeight + 28.0f + metrics.gap;
    }
    return metrics.rowHeight;
}

bool setupUsesTwoColumns(const eui::Screen& screen) {
    // 平板横屏常见的 1520x952 逻辑尺寸也应使用双栏：在线表单固定为
    // 9 行，单栏在 952 高度下会接近/超过窗口。离线/在线共用同一阈值，
    // 避免切换 Play mode 时整页在单栏和双栏之间跳变。
    return screen.width >= 1100.0f
        && screen.width >= screen.height * 1.35f
        && screen.height <= 1000.0f;
}

bool setupShowsResume() {
    return state.onlineSelected && !state.serverLocal
        && !state.savedToken.empty();
}

int setupRowCount() {
    // Language 行在离线和在线模式下都存在。
    if (!state.onlineSelected) return 7;
    // 在线固定五行：Play mode、Player name、Server、Address、Room action。
    int count = 6;
    if (state.onlineCreate == 0) {
        // 创建房间展开四个配置行；本地和远程加入只显示房间码。
        count += 4;
    } else {
        ++count;
    }
    return count;
}

float setupFormHeight(const SetupMetrics& metrics, float formWidth,
                      bool includeStart, int rowCount, bool twoColumns) {
    const float innerWidth = std::max(0.0f, formWidth - metrics.padding * 2.0f);
    const int rowLines = twoColumns ? (rowCount + 1) / 2 : rowCount;
    const float rowWidth = twoColumns
        ? std::max(0.0f, (innerWidth - metrics.gap) * 0.5f) : innerWidth;
    const float rowHeight = setupRowHeight(metrics, rowWidth);
    const float titleHeight = 48.0f * metrics.scale;
    const float subtitleHeight = 28.0f * metrics.scale;
    const float hintHeight = 36.0f * metrics.scale;
    const float buttonHeight = includeStart ? 52.0f * metrics.scale : 0.0f;
    const float resumeHeight = setupShowsResume()
        ? 44.0f * metrics.scale : 0.0f;
    const float rowBlockHeight = rowHeight * static_cast<float>(rowLines)
        + metrics.gap * static_cast<float>(std::max(0, rowLines - 1));
    const int outerChildren = 2 + 1 + 1 + 1
        + (includeStart ? 1 : 0) + (setupShowsResume() ? 1 : 0);
    return metrics.padding * 2.0f
        + titleHeight + subtitleHeight + rowBlockHeight
        + 1.0f + hintHeight + buttonHeight + resumeHeight
        + metrics.gap * static_cast<float>(outerChildren - 1)
        + 8.0f;
}

void startOfflineGame() {
    GameConfig config;
    config.playerName = state.playerName;
    config.playerCount = state.playerCount;
    config.initialChips = state.initialChips;
    config.humanPlayerIndex = state.humanPlayerIndex;
    config.mode = state.mode == 0 ? GameMode::Standard : GameMode::ShortDeck;
    if (controller.startGame(config)) {
        state.decisionPlayer = -1;
        holdem::gui::requestPresentation(
            holdem::gui::Presentation::Game, kTableWidth, kTableHeight);
    }
}

void composeSetup(eui::Ui& ui, const eui::Screen& screen) {
    // A merely non-portrait window is not wide enough for two columns once
    // controls and fonts are enlarged. Near-square windows use portrait flow.
    const bool landscape = screen.width >= screen.height * 1.35f;
    const bool twoColumns = setupUsesTwoColumns(screen);
    const bool showResume = setupShowsResume();
    const int rowCount = setupRowCount();

    float availableWidth = 0.0f;
    float availableHeight = 0.0f;
    float panelWidth = 0.0f;
    float desiredPanelHeight = 0.0f;
    auto computePanel = [&](const SetupMetrics& metrics) {
        const float viewportMargin = std::clamp(
            12.0f * metrics.scale, 10.0f, 16.0f);
        availableWidth = std::max(
            0.0f, screen.width - viewportMargin * 2.0f);
        availableHeight = std::max(
            0.0f, screen.height - viewportMargin * 2.0f);
        panelWidth = landscape
            ? availableWidth
            : std::min(680.0f * metrics.scale, availableWidth);
        if (landscape) {
            const float contentWidth = std::max(
                0.0f, panelWidth - metrics.padding * 2.0f);
            const float actionWidth = contentWidth * 0.22f;
            const float formWidth = std::max(
                0.0f, contentWidth - actionWidth - metrics.gap);
            desiredPanelHeight = setupFormHeight(
                metrics, formWidth, false, rowCount, twoColumns)
                + metrics.padding * 2.0f;
        } else {
            desiredPanelHeight = setupFormHeight(
                metrics, panelWidth, true, rowCount, twoColumns);
        }
    };

    SetupMetrics metrics = setupMetrics(screen, twoColumns, showResume);
    computePanel(metrics);
    // 双栏、行数或恢复按钮都可能让估算略高于可用高度；按实际比例最多
    // 收缩几轮，优先保证完整显示，极端小窗口仍由滚动视图兜底。
    float shrink = 1.0f;
    for (int attempt = 0;
         attempt < 4 && desiredPanelHeight > availableHeight; ++attempt) {
        const float ratio = availableHeight / desiredPanelHeight;
        shrink *= std::clamp(ratio * 0.97f, 0.80f, 0.98f);
        metrics = setupMetrics(screen, twoColumns, showResume, shrink);
        computePanel(metrics);
    }

    // 预留 2px 余量，避免内容高度与滚动视口恰好相等时出现无意义的滚动条。
    const float panelHeight = std::min(availableHeight, desiredPanelHeight + 2.0f);
    const float panelX = std::max(0.0f, (screen.width - panelWidth) * 0.5f);
    const float panelY = std::max(0.0f, (screen.height - panelHeight) * 0.5f);
    auto startAction = [] {
        if (state.onlineSelected) {
            beginOnline();
            return;
        }
        startOfflineGame();
    };

    auto composeForm = [&](eui::Ui& formUi, float formWidth, float formHeight,
                           bool includeStart) {
        formUi.column("setup.form")
            .size(formWidth, formHeight)
            .padding(metrics.padding).gap(metrics.gap)
            .content([&] {
                const float innerWidth = std::max(0.0f, formWidth - metrics.padding * 2.0f);
                text(formUi, "setup.title", "Bot or Fold", innerWidth,
                     48.0f * metrics.scale, metrics.titleFont);
                text(formUi, "setup.subtitle",
                     state.onlineSelected ? tr("Play online with other people", "和附近玩家在线对战")
                                          : tr("Create a new poker table", "创建新牌桌"),
                     innerWidth, 28.0f * metrics.scale, metrics.subtitleFont, kMuted);

                using SetupRowFn = std::function<void(eui::Ui&, float)>;
                std::vector<SetupRowFn> rows;
                rows.push_back([&](eui::Ui& rowUi, float width) {
                    setupRow(rowUi, metrics, "setup.language", tr("Language", "语言"), width,
                             [&](float controlWidth) {
                        components::segmented(rowUi, "setup.language.segmented")
                            .size(controlWidth, metrics.controlHeight)
                            .fontSize(metrics.controlFont)
                            .items({"English", "中文"})
                            .selected(state.chinese ? 1 : 0)
                            .onChange([](int value) {
                                state.chinese = value == 1;
                                saveLanguage();
                                state.setupScrollOffset = 0.0f;
                                app::detail::requestFullPaint();
                                app::requestUpdate();
                            }).build();
                    });
                });
                rows.push_back([&](eui::Ui& rowUi, float width) {
                    setupRow(rowUi, metrics, "setup.playmode", tr("Play mode", "游玩模式"), width,
                             [&](float controlWidth) {
                        components::segmented(rowUi, "setup.playmode.segmented")
                            .size(controlWidth, metrics.controlHeight)
                            .fontSize(metrics.controlFont)
                            .items({tr("Offline", "离线"), tr("Online", "在线")})
                            .selected(state.onlineSelected ? 1 : 0)
                            .onChange([](int value) {
                                state.onlineSelected = value == 1;
                                state.onlineError.clear();
                                state.setupScrollOffset = 0.0f;
                            }).build();
                    });
                });
                rows.push_back([&](eui::Ui& rowUi, float width) {
                    setupRow(rowUi, metrics, "setup.name", tr("Player name", "玩家名称"), width,
                             [&](float controlWidth) {
                        components::input(rowUi, "setup.name.input")
                            .size(controlWidth, metrics.controlHeight)
                            .fontSize(metrics.controlFont)
                            .value(state.playerName).placeholder(tr("Player", "玩家"))
                            .onChange([](const std::string& value) {
                                state.playerName = value;
                            }).build();
                    });
                });

                if (state.onlineSelected) {
                    rows.push_back([&](eui::Ui& rowUi, float width) {
                        setupRow(rowUi, metrics, "setup.net.location", tr("Server", "服务器"), width,
                                 [&](float controlWidth) {
                            components::segmented(rowUi, "setup.net.location.segmented")
                                .size(controlWidth, metrics.controlHeight)
                                .fontSize(metrics.controlFont)
                                .items({tr("Local", "本地"), tr("Remote", "远程")})
                                .selected(state.serverLocal ? 0 : 1)
                                .onChange([](int value) {
                                    state.serverLocal = value == 0;
                                    if (state.serverLocal) state.serverAddress = "127.0.0.1:7777";
                                    state.onlineError.clear();
                                    state.setupScrollOffset = 0.0f;
                                }).build();
                        });
                    });

                    // Address 与 Room action 始终占据固定行高。Local 模式
                    // 显示本机提示而不是移除该行，避免切换 Server 时整页
                    // 重新排版、输入框跳动以及面板高度突然增加。
                    rows.push_back([&](eui::Ui& rowUi, float width) {
                        setupRow(rowUi, metrics, "setup.net.server", tr("Address", "地址"), width,
                                 [&](float controlWidth) {
                            if (state.serverLocal && state.onlineCreate == 0) {
                                rowUi.stack("setup.net.local.address")
                                    .size(controlWidth, metrics.controlHeight)
                                    .content([&] {
                                        rowUi.rect("setup.net.local.address.bg")
                                            .size(controlWidth, metrics.controlHeight)
                                            .color(kBackground).radius(6.0f)
                                            .border(1.0f, kBorder).build();
                                        textAt(rowUi, "setup.net.local.address.text",
                                               tr("Created on this device", "本机创建"),
                                               0.0f, 0.0f, controlWidth,
                                               metrics.controlHeight,
                                               metrics.controlFont * 0.82f,
                                               kMuted,
                                               eui::HorizontalAlign::Center);
                                    }).build();
                            } else {
                                components::input(rowUi, "setup.net.server.input")
                                    .size(controlWidth, metrics.controlHeight)
                                    .fontSize(metrics.controlFont)
                                    .value(state.serverAddress)
                                    .placeholder("192.168.1.2:7777")
                                    .onChange([](const std::string& value) {
                                        state.serverAddress = value;
                                    }).build();
                            }
                        });
                    });
                    rows.push_back([&](eui::Ui& rowUi, float width) {
                        setupRow(rowUi, metrics, "setup.net.action", tr("Room action", "房间操作"), width,
                                 [&](float controlWidth) {
                            components::segmented(rowUi, "setup.net.action.segmented")
                                .size(controlWidth, metrics.controlHeight)
                                .fontSize(metrics.controlFont)
                                .items({tr("Create room", "创建房间"), tr("Join room", "加入房间")})
                                .selected(state.onlineCreate)
                                .onChange([](int value) {
                                    state.onlineCreate = value;
                                    state.onlineError.clear();
                                    state.setupScrollOffset = 0.0f;
                                }).build();
                        });
                    });

                    auto addCreateRows = [&] {
                        rows.push_back([&](eui::Ui& rowUi, float width) {
                            setupRow(rowUi, metrics, "setup.players", tr("Seats", "座位数"), width,
                                     [&](float controlWidth) {
                                components::stepper(rowUi, "setup.players.stepper")
                                    .size(controlWidth, metrics.controlHeight)
                                    .fontSize(metrics.controlFont)
                                    .value(state.playerCount).min(2).max(9)
                                    .onChange([](long long value) {
                                        state.playerCount = static_cast<int>(value);
                                    }).build();
                            });
                        });
                        rows.push_back([&](eui::Ui& rowUi, float width) {
                            setupRow(rowUi, metrics, "setup.bots", tr("Bots", "机器人"), width,
                                     [&](float controlWidth) {
                                components::segmented(rowUi, "setup.bots.segmented")
                                    .size(controlWidth, metrics.controlHeight)
                                    .fontSize(metrics.controlFont)
                                    .items({tr("No bots", "不补"), tr("Fill seats", "补满")})
                                    .selected(state.onlineBots)
                                    .onChange([](int value) {
                                        state.onlineBots = value;
                                    }).build();
                            });
                        });
                        rows.push_back([&](eui::Ui& rowUi, float width) {
                            setupRow(rowUi, metrics, "setup.mode", tr("Game mode", "牌组模式"), width,
                                     [&](float controlWidth) {
                                components::segmented(rowUi, "setup.mode.segmented")
                                    .size(controlWidth, metrics.controlHeight)
                                    .fontSize(metrics.controlFont)
                                    .items({tr("Standard", "标准"), tr("Short Deck", "短牌")})
                                    .selected(state.mode)
                                    .onChange([](int value) {
                                        state.mode = value;
                                    }).build();
                            });
                        });
                        rows.push_back([&](eui::Ui& rowUi, float width) {
                            setupRow(rowUi, metrics, "setup.chips", tr("Starting chips", "初始筹码"), width,
                                     [&](float controlWidth) {
                                components::stepper(rowUi, "setup.chips.stepper")
                                    .size(controlWidth, metrics.controlHeight)
                                    .fontSize(metrics.controlFont)
                                    .value(state.initialChips).step(50).min(50).max(5000)
                                    .onChange([](long long value) {
                                        state.initialChips = static_cast<int>(value);
                                    }).build();
                            });
                        });
                    };

                    if (state.onlineCreate == 1) {
                        rows.push_back([&](eui::Ui& rowUi, float width) {
                            setupRow(rowUi, metrics, "setup.net.code", tr("Room code", "房间码"), width,
                                     [&](float controlWidth) {
                                components::input(rowUi, "setup.net.code.input")
                                    .size(controlWidth, metrics.controlHeight)
                                    .fontSize(metrics.controlFont)
                                    .value(state.joinCode)
                                    .placeholder("1234")
                                    .onChange([](const std::string& value) {
                                        state.joinCode = value;
                                    }).build();
                            });
                        });
                    } else {
                        addCreateRows();
                    }
                } else {
                    rows.push_back([&](eui::Ui& rowUi, float width) {
                        setupRow(rowUi, metrics, "setup.mode", tr("Game mode", "牌组模式"), width,
                                 [&](float controlWidth) {
                            components::segmented(rowUi, "setup.mode.segmented")
                                .size(controlWidth, metrics.controlHeight)
                                .fontSize(metrics.controlFont)
                                .items({tr("Standard", "标准"), tr("Short Deck", "短牌")})
                                .selected(state.mode)
                                .onChange([](int value) {
                                    state.mode = value;
                                }).build();
                        });
                    });
                    rows.push_back([&](eui::Ui& rowUi, float width) {
                        setupRow(rowUi, metrics, "setup.players", tr("Players", "玩家人数"), width,
                                 [&](float controlWidth) {
                            components::stepper(rowUi, "setup.players.stepper")
                                .size(controlWidth, metrics.controlHeight)
                                .fontSize(metrics.controlFont)
                                .value(state.playerCount).min(2).max(9)
                                .onChange([](long long value) {
                                    state.playerCount = static_cast<int>(value);
                                    state.humanPlayerIndex = std::min(
                                        state.humanPlayerIndex,
                                        state.playerCount - 1);
                                }).build();
                        });
                    });
                    rows.push_back([&](eui::Ui& rowUi, float width) {
                        setupRow(rowUi, metrics, "setup.chips", tr("Starting chips", "初始筹码"), width,
                                 [&](float controlWidth) {
                            components::stepper(rowUi, "setup.chips.stepper")
                                .size(controlWidth, metrics.controlHeight)
                                .fontSize(metrics.controlFont)
                                .value(state.initialChips).step(50).min(50).max(5000)
                                .onChange([](long long value) {
                                    state.initialChips = static_cast<int>(value);
                                }).build();
                        });
                    });
                    rows.push_back([&](eui::Ui& rowUi, float width) {
                        setupRow(rowUi, metrics, "setup.position", tr("Your position", "你的位置"), width,
                                 [&](float controlWidth) {
                            composePositionSelector(rowUi, metrics, controlWidth);
                        });
                    });
                }

                if (twoColumns) {
                    const int rowCount = static_cast<int>(rows.size());
                    const int rowsPerColumn = (rowCount + 1) / 2;
                    const float columnWidth = std::max(
                        0.0f, (innerWidth - metrics.gap) * 0.5f);
                    const float rowHeight = setupRowHeight(metrics, columnWidth);
                    const float rowBlockHeight = rowHeight
                            * static_cast<float>(rowsPerColumn)
                        + metrics.gap * static_cast<float>(
                            std::max(0, rowsPerColumn - 1));
                    formUi.row("setup.rowblock")
                        .size(innerWidth, rowBlockHeight)
                        .gap(metrics.gap)
                        .content([&] {
                            for (int column = 0; column < 2; ++column) {
                                const int begin = column * rowsPerColumn;
                                const int end = std::min(
                                    begin + rowsPerColumn, rowCount);
                                formUi.column(
                                        "setup.column." + std::to_string(column))
                                    .size(columnWidth, rowBlockHeight)
                                    .gap(metrics.gap)
                                    .content([&, begin, end] {
                                        for (int i = begin; i < end; ++i) {
                                            rows[static_cast<std::size_t>(i)](
                                                formUi, columnWidth);
                                        }
                                    }).build();
                            }
                        }).build();
                } else {
                    for (const SetupRowFn& row : rows) {
                        row(formUi, innerWidth);
                    }
                }

                formUi.rect("setup.divider").size(innerWidth, 1.0f).color(kBorder).build();
                std::string hint =
                    tr("Your position is shown by its poker name (SB, BB, UTG, CO, D).", "位置按扑克名称显示（小盲、大盲、枪口、后位、庄家）。");
                eui::Color hintColor = kMuted;
                if (state.onlineSelected) {
                    if (!state.onlineError.empty()) {
                        hint = state.onlineError;
                        hintColor = kRedHover;
                    } else if (state.serverLocal && state.onlineCreate == 0) {
                        hint = tr("A local server starts on this device when you create the room.", "创建房间时将在这台设备启动本地服务器。");
                    } else if (state.onlineCreate == 1) {
                        hint = state.serverLocal
                            ? tr("Join the existing local server; use the owner’s actual port and room code.", "加入本机已有服务器；请填写房主实际端口和房间码。")
                            : tr("Enter the 4-digit room code shared by the room owner.", "输入房主分享的 4 位数字房间码。");
                    } else {
                        hint = tr("Create a room on the remote server.", "在远程服务器上创建房间。");
                    }
                }
                text(formUi, "setup.hint", hint, innerWidth,
                     36.0f * metrics.scale, metrics.hintFont, hintColor);
                if (includeStart) {
                    components::button(formUi, "setup.start")
                        .size(innerWidth, 52.0f * metrics.scale)
                        .text(state.onlineSelected
                            ? (state.serverLocal && state.onlineCreate == 0
                                ? tr("Create local room", "创建本地房间")
                                : (state.onlineCreate == 1
                                    ? tr("Join room", "加入房间") : tr("Create online room", "创建在线房间")))
                            : tr("Start", "开始"))
                        .fontSize(metrics.buttonFont).radius(7.0f)
                        .colors(kGreen, kGreenHover, kGreenPressed)
                        .onClick(startAction).build();
                }
                if (setupShowsResume()) {
                    components::button(formUi, "setup.resume")
                        .size(innerWidth, 44.0f * metrics.scale)
                        .text(tr("Resume saved session", "恢复上次会话"))
                        .fontSize(metrics.buttonFont * 0.82f).radius(7.0f)
                        .theme(components::theme::dark(), false)
                        .onClick(beginOnlineResume).build();
                }
            }).build();
    };

    ui.stack("setup.root")
        .size(screen.width, screen.height)
        .content([&] {
            ui.rect("setup.background").size(screen.width, screen.height).color(kBackground).build();
            ui.stack("setup.panel")
                .position(panelX, panelY).size(panelWidth, panelHeight)
                .content([&] {
                    ui.rect("setup.panel.background")
                        .size(panelWidth, panelHeight)
                        .color(kSurface).radius(10.0f).border(1.0f, kBorder)
                        .shadow(28.0f, 0.0f, 10.0f, {0.0f, 0.0f, 0.0f, 0.34f})
                        .build();
                    const float contentHeight = panelHeight - metrics.padding * 2.0f;
                    if (landscape) {
                        const float contentWidth = panelWidth - metrics.padding * 2.0f;
                        const float actionWidth = contentWidth * 0.22f;
                        const float formWidth = contentWidth - actionWidth - metrics.gap;
                        ui.row("setup.landscape.content")
                            .position(metrics.padding, metrics.padding)
                            .size(contentWidth, contentHeight).gap(metrics.gap)
                            .content([&] {
                                components::scrollView(ui, "setup.landscape.form.scroll")
                                    .size(formWidth, contentHeight)
                                    .offset(state.setupScrollOffset)
                                    .step(52.0f * metrics.scale)
                                    .scrollbarWidth(7.0f * metrics.scale)
                                    .scrollbarGap(5.0f * metrics.scale)
                                    .onChange([](float value) {
                                        state.setupScrollOffset = value;
                                    })
                                    .content([&](eui::Ui& contentUi, float scrollWidth, float) {
                                        composeForm(contentUi, scrollWidth,
                                            setupFormHeight(metrics, scrollWidth, false, setupRowCount(), twoColumns), false);
                                    }).build();
                                ui.stack("setup.action.panel")
                                    .size(actionWidth, contentHeight)
                                    .content([&] {
                                        ui.rect("setup.action.background")
                                            .size(actionWidth, contentHeight)
                                            .color(kSurfaceRaised).radius(8.0f)
                                            .border(1.0f, kBorder).build();
                                        const float buttonWidth = actionWidth * 0.56f;
                                        const float buttonHeight = contentHeight * 0.78f;
                                        const float buttonX = (actionWidth - buttonWidth) * 0.5f;
                                        const float buttonY = (contentHeight - buttonHeight) * 0.5f;
                                        const std::string actionWord =
                                            state.onlineSelected
                                                ? (state.onlineCreate == 1
                                                    ? tr("JOIN", "加入房间")
                                                    : tr("CREATE", "创建房间"))
                                                : tr("START", "开始游戏");
                                        // 右侧操作面板很高，旧实现沿用表单按钮
                                        // 字号，导致大按钮里只有一小串竖排字母。
                                        const float actionFont = std::clamp(
                                            buttonWidth * 0.32f, 24.0f, 56.0f);
                                        components::button(ui, "setup.start")
                                            .position(buttonX, buttonY)
                                            .size(buttonWidth, buttonHeight)
                                            .text(verticalWord(actionWord))
                                            .fontSize(actionFont).radius(7.0f)
                                            .colors(kGreen, kGreenHover, kGreenPressed)
                                            .onClick(startAction).build();
                                    }).build();
                            }).build();
                    } else {
                        components::scrollView(ui, "setup.scroll")
                            .position(0.0f, 0.0f).size(panelWidth, panelHeight)
                            .offset(state.setupScrollOffset).step(52.0f * metrics.scale)
                            .scrollbarWidth(7.0f * metrics.scale)
                            .scrollbarGap(5.0f * metrics.scale)
                            .onChange([](float value) { state.setupScrollOffset = value; })
                            .content([&](eui::Ui& contentUi, float contentWidth, float) {
                                composeForm(contentUi, contentWidth,
                                    setupFormHeight(metrics, contentWidth, true, setupRowCount(), twoColumns), true);
                            }).build();
                    }
                }).build();
        }).build();
}

std::string onlineStatusText(const holdem::client::RemoteView& view) {
    if (state.onlineConnecting) {
        return tr("Connecting to ", "正在连接 ") + state.serverAddress + "……";
    }
    if (!state.onlineError.empty()) return state.onlineError;
    switch (view.phase) {
    case holdem::client::SessionPhase::Disconnected:
        return view.sessionToken.empty()
            ? tr("Disconnected.", "连接已断开。")
            : tr("Connection lost. Reconnecting...", "连接中断，正在重连……");
    case holdem::client::SessionPhase::Connecting:
        return tr("Connected. Waiting for the server handshake...", "已连接，等待服务器握手……");
    case holdem::client::SessionPhase::Lobby:
        if (state.onlineIntent == 1) return tr("Creating room...", "正在创建房间……");
        if (state.onlineIntent == 2) return tr("Joining room...", "正在加入房间……");
        return tr("Connected.", "已连接。");
    case holdem::client::SessionPhase::InRoom:
        return tr("In room.", "房间中。");
    case holdem::client::SessionPhase::InHand:
        return tr("Hand in progress.", "牌局进行中。");
    case holdem::client::SessionPhase::Reconnecting:
        return tr("Reconnecting...", "正在重连……");
    }
    return tr("Unknown state.", "未知状态。");
}

void composeOnlineWaiting(eui::Ui& ui, const eui::Screen& screen,
                          const holdem::client::RemoteView& view) {
    const float panelWidth = std::min(560.0f, std::max(320.0f, screen.width - 48.0f));
    const bool hosting = state.localHostActive;
    const float panelHeight = hosting ? 390.0f : 300.0f;
    const float panelX = std::max(0.0f, (screen.width - panelWidth) * 0.5f);
    const float panelY = std::max(0.0f, (screen.height - panelHeight) * 0.5f);
    ui.stack("online.waiting.panel")
        .position(panelX, panelY).size(panelWidth, panelHeight)
        .content([&] {
            ui.rect("online.waiting.bg").size(panelWidth, panelHeight)
                .color(kSurface).radius(10.0f).border(1.0f, kBorder)
                .shadow(28.0f, 0.0f, 10.0f, {0.0f, 0.0f, 0.0f, 0.34f}).build();
            textAt(ui, "online.waiting.title", tr("Online", "在线"), 24.0f, 24.0f,
                   panelWidth - 48.0f, 48.0f, 34.0f, kText,
                   eui::HorizontalAlign::Center);
            textAt(ui, "online.waiting.status", onlineStatusText(view),
                   32.0f, 90.0f, panelWidth - 64.0f, 62.0f, 18.0f,
                   state.onlineError.empty() ? kMuted : kRedHover,
                   eui::HorizontalAlign::Center);
            textAt(ui, "online.waiting.server",
                   hosting ? tr("Local server", "本机服务器") : state.serverAddress,
                   32.0f, 158.0f, panelWidth - 64.0f, 28.0f, 15.0f, kMuted,
                   eui::HorizontalAlign::Center);
            if (hosting) {
                textAt(ui, "online.waiting.host.title",
                       tr("Hosting for nearby players", "为附近玩家提供房间"), 32.0f, 194.0f,
                       panelWidth - 64.0f, 26.0f, 17.0f, kGold,
                       eui::HorizontalAlign::Center);
                textAt(ui, "online.waiting.host.address",
                       localHostAddressText(), 32.0f, 224.0f,
                       panelWidth - 64.0f, 34.0f, 16.0f, kText,
                       eui::HorizontalAlign::Center);
                textAt(ui, "online.waiting.host.hint",
                       tr("Guests: choose Online -> Join room", "其他玩家：在线 → 加入房间"), 32.0f, 262.0f,
                       panelWidth - 64.0f, 26.0f, 14.0f, kMuted,
                       eui::HorizontalAlign::Center);
            }
            components::button(ui, "online.waiting.back")
                .position((panelWidth - 180.0f) * 0.5f, panelHeight - 76.0f)
                .size(190.0f, 50.0f).text(tr("Back to setup", "返回设置")).fontSize(16.0f)
                .radius(7.0f)
                .theme(components::theme::dark(), false)
                .onClick([] { leaveOnline(false); }).build();
        }).build();
}

struct RoomSeatInfo {
    int seat = 0;
    bool empty = false;
    bool owner = false;
    bool connected = true;
    bool ready = false;
    bool bot = false;
    bool sittingOut = false;
};

void composeSeat(eui::Ui& ui, const PlayerSnapshot& player, bool dealer,
                 bool winner, bool showCards, bool botThinking,
                 float x, float y, float width, float height,
                 const RoomSeatInfo* roomSeat = nullptr,
                 const std::function<void()>& onActivate = {},
                 float actionTimeFraction = -1.0f);

void composeLobbyTableStage(eui::Ui& ui,
                            const holdem::client::RemoteView& view,
                            const holdem::protocol::RoomState& room,
                            float x, float y, float width, float height) {
    const holdem::protocol::RoomSeat* own = ownRoomSeat(view);
    const bool waitingPhase =
        room.phase == holdem::protocol::RoomPhase::Waiting
        || room.phase == holdem::protocol::RoomPhase::Settled;

    ui.stack("lobby.table.stage")
        .position(x, y).size(width, height)
        .content([&] {
            const float tableX = width * table_layout::kTableXRatio;
            const float tableY = height * table_layout::kTableYRatio;
            const float tableWidth = width * table_layout::kTableWidthRatio;
            const float tableHeight = height * table_layout::kTableHeightRatio;
            ui.rect("lobby.table.shadow")
                .position(tableX - 10.0f, tableY + 8.0f)
                .size(tableWidth + 20.0f, tableHeight + 18.0f)
                .color({0.025f, 0.055f, 0.038f, 1.0f})
                .radius(tableHeight * 0.5f).build();
            ui.rect("lobby.table.rail")
                .position(tableX - 6.0f, tableY - 6.0f)
                .size(tableWidth + 12.0f, tableHeight + 12.0f)
                .color(kFeltEdge).radius(tableHeight * 0.5f)
                .border(6.0f, {0.22f, 0.13f, 0.065f, 1.0f}).build();
            ui.rect("lobby.table.felt")
                .position(tableX, tableY).size(tableWidth, tableHeight)
                .color(kFelt).radius(tableHeight * 0.5f)
                .border(2.0f, {0.20f, 0.64f, 0.37f, 0.58f}).build();

            textAt(ui, "lobby.table.code", tr("Room ", "房间 ") + room.roomCode,
                   0.0f, height * 0.42f, width, 48.0f, 40.0f, kText,
                   eui::HorizontalAlign::Center);
            const std::string seatedText =
                std::to_string(room.seats.size()) + " / "
                + std::to_string(room.config.maxSeats) + tr(" seated", " 已入座");
            textAt(ui, "lobby.table.seated", seatedText,
                   0.0f, height * 0.42f + 50.0f, width, 34.0f, 22.0f, kMuted,
                   eui::HorizontalAlign::Center);
            textAt(ui, "lobby.table.phase", roomPhaseText(room.phase),
                   0.0f, height * 0.42f + 86.0f, width, 32.0f, 20.0f,
                   room.phase == holdem::protocol::RoomPhase::InHand ? kGold : kMuted,
                   eui::HorizontalAlign::Center);
            if (state.localHostActive) {
                textAt(ui, "lobby.table.host",
                       tr("Host ", "主机 ") + localHostAddressText(),
                       0.0f, height * 0.42f + 122.0f, width, 30.0f, 18.0f,
                       kGold, eui::HorizontalAlign::Center);
            }

            const int count = room.config.maxSeats;
            const int humanIndex = own != nullptr ? own->seat : 0;
            const float seatWidth = std::clamp(
                width * (count >= table_layout::kCrowdedPlayerCount
                    ? table_layout::kCrowdedSeatWidthRatio
                    : table_layout::kNormalSeatWidthRatio),
                table_layout::kSeatMinWidth,
                table_layout::kSeatMaxWidth);
            const float seatHeight = seatWidth * table_layout::kSeatHeightToWidth;
            const float radiusX = std::min(
                width * table_layout::kSeatRadiusXRatio,
                width * 0.5f - seatWidth * table_layout::kSeatHorizontalEdgeReserve);
            const float radiusY = std::min(
                height * table_layout::kSeatRadiusYRatio,
                height * 0.5f - seatHeight * table_layout::kSeatVerticalEdgeReserve);
            const float centerX = width * 0.5f;
            const float centerY = height * table_layout::kSeatCenterYRatio;

            for (int seatIndex = 0; seatIndex < count; ++seatIndex) {
                const int relative = (seatIndex - humanIndex + count) % count;
                const float angle = kPi * 0.5f
                    + 2.0f * kPi * static_cast<float>(relative)
                        / static_cast<float>(count);

                float offsetX = 0.0f;
                float offsetY = 0.0f;
                if (count == 9) {
                    switch (relative) {
                    case 1:
                        offsetX = -width * table_layout::kNineSeatLowerSideOutwardXRatio;
                        offsetY = height * table_layout::kNineSeatLowerSideDownYRatio;
                        break;
                    case 3:
                        offsetX = -width * table_layout::kNineSeatUpperCornerOutwardXRatio;
                        offsetY = -height * table_layout::kNineSeatUpperCornerUpYRatio;
                        break;
                    case 6:
                        offsetX = width * table_layout::kNineSeatUpperCornerOutwardXRatio;
                        offsetY = -height * table_layout::kNineSeatUpperCornerUpYRatio;
                        break;
                    case 8:
                        offsetX = width * table_layout::kNineSeatLowerSideOutwardXRatio;
                        offsetY = height * table_layout::kNineSeatLowerSideDownYRatio;
                        break;
                    default:
                        break;
                    }
                }

                const float seatX = std::clamp(
                    centerX + radiusX * std::cos(angle) - seatWidth * 0.5f + offsetX,
                    2.0f, width - seatWidth - 2.0f);
                const float seatY = std::clamp(
                    centerY + radiusY * std::sin(angle) - seatHeight * 0.5f + offsetY,
                    2.0f, height - seatHeight - 2.0f);

                const holdem::protocol::RoomSeat* occupant = nullptr;
                for (const holdem::protocol::RoomSeat& seat : room.seats) {
                    if (seat.seat == seatIndex) {
                        occupant = &seat;
                        break;
                    }
                }
                const bool isOwn = occupant != nullptr
                    && occupant->playerId == view.playerId;
                const bool canSit = occupant == nullptr && waitingPhase
                    && !(own != nullptr && own->ready);

                PlayerSnapshot player;
                player.index = seatIndex;
                player.name = occupant == nullptr ? tr("Empty seat", "虚位以待") : occupant->name;
                player.human = isOwn;
                player.chips = room.config.startingChips;

                RoomSeatInfo roomSeat;
                roomSeat.seat = seatIndex;
                roomSeat.empty = occupant == nullptr;
                roomSeat.owner = occupant != nullptr
                    && occupant->playerId == room.ownerId;
                roomSeat.connected = occupant != nullptr && occupant->connected;
                roomSeat.ready = occupant != nullptr && occupant->ready;
                roomSeat.bot = occupant != nullptr && occupant->isBot;
                roomSeat.sittingOut = occupant != nullptr && occupant->sittingOut;

                std::function<void()> activate;
                if (canSit) {
                    activate = [seatIndex] { remote.sit(seatIndex); };
                }
                composeSeat(ui, player, false, false, false, false,
                            seatX, seatY, seatWidth, seatHeight,
                            &roomSeat, activate, -1.0f);
            }
        }).build();
}

void composeOnlineRoom(eui::Ui& ui, const eui::Screen& screen,
                       const holdem::client::RemoteView& view) {
    ui.stack("online.root")
        .size(screen.width, screen.height)
        .content([&] {
            ui.rect("online.background").size(screen.width, screen.height)
                .color(kBackground).build();
            if (!view.room.has_value()) {
                composeOnlineWaiting(ui, screen, view);
                return;
            }

            const holdem::protocol::RoomState& room = *view.room;
            const holdem::protocol::RoomSeat* own = ownRoomSeat(view);
            const bool seated = own != nullptr;
            const bool ready = seated && own->ready;
            const bool waitingPhase =
                room.phase == holdem::protocol::RoomPhase::Waiting
                || room.phase == holdem::protocol::RoomPhase::Settled;

            const float shellWidth = std::max(
                table_layout::kShellMinWidth,
                screen.width * table_layout::kShellWidthRatio);
            const float shellHeight = std::max(
                table_layout::kShellMinHeight,
                screen.height * table_layout::kShellHeightRatio);
            const float innerWidth = shellWidth - table_layout::kShellPadding * 2.0f;
            const float stageY = table_layout::kShellPadding
                + table_layout::kHeaderHeight + table_layout::kSectionGap;
            const float stageHeight = shellHeight
                - table_layout::kShellPadding * 2.0f
                - table_layout::kHeaderHeight
                - table_layout::kFooterHeight
                - table_layout::kSectionGap * 2.0f;
            const float shellX = std::max(
                0.0f, (screen.width - shellWidth) * 0.5f);
            const float shellY = std::max(
                0.0f, (screen.height - shellHeight) * 0.5f);
            const float footerY = stageY + stageHeight + table_layout::kSectionGap;

            ui.stack("online.shell")
                .position(shellX, shellY).size(shellWidth, shellHeight)
                .content([&] {
                    ui.row("online.header")
                        .position(table_layout::kShellPadding,
                                  table_layout::kShellPadding)
                        .size(innerWidth, table_layout::kHeaderHeight)
                        .alignItems(eui::Align::CENTER)
                        .content([&] {
                            ui.stack("online.header.left")
                                .size(innerWidth * 0.32f,
                                      table_layout::kHeaderHeight)
                                .content([&] {
                                    textAt(ui, "online.header.title",
                                           "Bot or Fold", 0.0f, 0.0f,
                                           innerWidth * 0.32f, 42.0f, 36.0f, kText);
                                    textAt(ui, "online.header.room",
                                           tr("Room ", "房间 ") + room.roomCode,
                                           0.0f, 44.0f, innerWidth * 0.32f, 30.0f,
                                           17.0f, kMuted);
                                }).build();
                            text(ui, "online.header.phase",
                                 roomPhaseText(room.phase),
                                 innerWidth * 0.36f, 44.0f, 28.0f,
                                 room.phase == holdem::protocol::RoomPhase::InHand
                                     ? kGold : kMuted,
                                 eui::HorizontalAlign::Center);
                            text(ui, "online.header.config",
                                 std::string(room.config.mode == GameMode::ShortDeck
                                     ? tr("Short Deck", "短牌") : tr("Standard", "标准"))
                                     + "  |  " + std::to_string(room.config.maxSeats)
                                     + tr(" seats  |  ", " 座  |  ")
                                     + std::to_string(room.config.startingChips)
                                     + tr(" chips", " 筹码"),
                                 innerWidth * 0.32f, 44.0f, 17.0f, kMuted,
                                 eui::HorizontalAlign::Right);
                        }).build();

                    composeLobbyTableStage(ui, view, room,
                                           table_layout::kShellPadding,
                                           stageY, innerWidth, stageHeight);

                    ui.stack("online.footer")
                        .position(table_layout::kShellPadding, footerY)
                        .size(innerWidth, table_layout::kFooterHeight)
                        .content([&] {
                            float actionX = 0.0f;
                            const auto addAction = [&](const std::string& id,
                                                       const std::string& label,
                                                       float width,
                                                       const eui::Color& normal,
                                                       const eui::Color& hover,
                                                       const eui::Color& pressed,
                                                       const std::function<void()>& callback,
                                                       bool enabled = true) {
                                components::button(ui, id)
                                    .position(actionX, 0.0f).size(width, 56.0f)
                                    .text(label).radius(7.0f).fontSize(18.0f)
                                    .colors(normal, hover, pressed)
                                    .disabled(!enabled)
                                    .onClick(callback).build();
                                actionX += width + 12.0f;
                            };

                            if (seated && waitingPhase) {
                                addAction("online.action.stand", tr("Stand", "离座"), 124.0f,
                                          kSurfaceRaised, kBorder, kSurface,
                                          [] { remote.stand(); });
                                if (own->sittingOut) {
                                    addAction("online.action.rebuy", tr("Re-buy", "重买"), 134.0f,
                                              kGold, kGoldHover, kGoldPressed,
                                              [] { remote.rebuy(); });
                                } else if (!ready) {
                                    addAction("online.action.ready", tr("Ready", "准备"), 134.0f,
                                              kGreen, kGreenHover, kGreenPressed,
                                              [] { remote.setReady(true); });
                                } else {
                                    addAction("online.action.unready", tr("Unready", "取消准备"),
                                              146.0f, kGold, kGoldHover, kGoldPressed,
                                              [] { remote.setReady(false); });
                                }
                            }
                            const bool canStartHand = roomCanStart(room);
                            if (isRoomOwner(view)
                                && room.phase == holdem::protocol::RoomPhase::Waiting) {
                                addAction("online.action.start", tr("Start game", "开始游戏"),
                                          172.0f, kGreen, kGreenHover, kGreenPressed,
                                          [] { remote.startGame(); }, canStartHand);
                            }
                            if (isRoomOwner(view)
                                && room.phase == holdem::protocol::RoomPhase::Settled) {
                                addAction("online.action.next", tr("Next hand", "下一手"),
                                          158.0f, kGreen, kGreenHover, kGreenPressed,
                                          [] { remote.nextHand(); }, canStartHand);
                            }
                            if (view.table.has_value()) {
                                addAction("online.action.table", tr("View table", "查看牌桌"),
                                          158.0f, kGold, kGoldHover, kGoldPressed,
                                          [] {
                                              state.onlineShowTable = true;
                                              app::detail::requestFullPaint();
                                              app::requestUpdate();
                                          });
                            }

                            if (actionX <= 1.0f) {
                                const std::string hint = !seated
                                    ? tr("Click an empty seat at the table to sit down.", "点击桌面空座入座。")
                                    : (waitingPhase
                                        ? tr("Waiting for the room to start.", "等待房间开始。")
                                        : tr("Hand in progress.", "牌局进行中。"));
                                textAt(ui, "online.footer.hint", hint, 0.0f, 0.0f,
                                       innerWidth - 146.0f, 56.0f, 17.0f, kMuted);
                            }

                            components::button(ui, "online.action.leave")
                                .position(innerWidth - 124.0f, 0.0f)
                                .size(124.0f, 56.0f).text(tr("Leave", "离开")).radius(7.0f)
                                .fontSize(18.0f)
                                .colors(kRed, kRedHover, kRedPressed)
                                .onClick([] { leaveOnline(true); }).build();
                        }).build();
                }).build();
        }).build();
}

void composeSeat(eui::Ui& ui, const PlayerSnapshot& player, bool dealer,
                 bool winner, bool showCards, bool botThinking,
                 float x, float y, float width, float height,
                 const RoomSeatInfo* roomSeat,
                 const std::function<void()>& onActivate,
                 float actionTimeFraction) {
    const std::string id = "game.seat." + std::to_string(player.index);
    eui::Color background = player.human
        ? eui::Color{0.11f, 0.18f, 0.15f, 0.98f}
        : eui::Color{0.075f, 0.105f, 0.092f, 0.96f};
    if (player.folded) background = {0.10f, 0.10f, 0.10f, 0.82f};
    if (roomSeat != nullptr) {
        if (roomSeat->empty) {
            background = {0.060f, 0.075f, 0.066f, 0.90f};
        } else if (!roomSeat->connected && !roomSeat->bot) {
            background = {0.17f, 0.085f, 0.085f, 0.94f};
        } else if (roomSeat->sittingOut) {
            background = {0.095f, 0.095f, 0.095f, 0.92f};
        } else if (roomSeat->ready) {
            background = {0.085f, 0.16f, 0.115f, 0.96f};
        } else {
            // 已入座但未准备：与牌局 waiting 状态一致使用黄色，
            // 不再因“本人”而显示成已准备的绿色。
            background = {0.155f, 0.125f, 0.055f, 0.94f};
        }
    }

    const bool roomEmpty = roomSeat != nullptr && roomSeat->empty;
    float borderWidth = winner ? 3.0f : (player.active ? 2.0f : 1.0f);
    eui::Color borderColor = winner ? kRedHover
        : (player.active ? kGold : kBorder);
    if (roomSeat != nullptr) {
        borderWidth = 1.0f;
        borderColor = roomSeat->empty ? kBorder
            : (!roomSeat->connected && !roomSeat->bot ? kRedHover
               : (roomSeat->sittingOut ? kMuted
                  : (roomSeat->ready ? kGreen : kGold)));
    }
    // 行动倒计时激活时，进度条本身就是边框；隐藏原有整圈边框，
    // 避免“剩余进度 + 完整高亮边框”同时出现造成误读。
    if (actionTimeFraction >= 0.0f) {
        borderWidth = 0.0f;
    }

    ui.stack(id)
        .position(x, y).size(width, height)
        .content([&] {
            ui.rect(id + ".bg")
                .size(width, height).color(background).radius(9.0f)
                .border(borderWidth, borderColor)
                .shadow(winner ? 20.0f : (player.active ? 18.0f : 8.0f), 0.0f, 4.0f,
                        winner ? eui::Color{0.76f, 0.25f, 0.27f, 0.42f}
                               : (player.active ? eui::Color{0.85f, 0.62f, 0.14f, 0.34f}
                                                  : eui::Color{0.0f, 0.0f, 0.0f, 0.24f}))
                .transition(motion::kSeatHighlightDuration, core::Ease::OutCubic)
                .animate(core::AnimProperty::Color | core::AnimProperty::Border
                         | core::AnimProperty::Shadow)
                .build();

            // 房间阶段还没有发牌，所有座位（含已入座玩家）都不绘制牌位。
            if (roomSeat == nullptr) {
                const float cardWidth = std::min(
                    height * table_layout::kHoleCardHeightRatio
                        / table_layout::kCardHeightToWidth,
                    width * table_layout::kHoleCardMaxWidthRatio);
                const float cardHeight = cardWidth * table_layout::kCardHeightToWidth;
                const float cardX = width * table_layout::kHoleCardXRatio;
                const float cardY = height * table_layout::kHoleCardYRatio;
                const float cardStep = cardWidth * table_layout::kHoleCardStepRatio;
                const CardSnapshot* first =
                    player.cards.empty() ? nullptr : &player.cards[0];
                const CardSnapshot* second =
                    player.cards.size() < 2 ? nullptr : &player.cards[1];
                // Fold 后保留稳定卡牌容器但隐藏所有层；摊牌时牌面层会从该
                // 隐藏状态翻转出现。ID 采用 seat.<n>.cards.<n> 的固定层级。
                // 本人即使已弃牌也继续显示底牌，只对对手隐藏弃牌。
                const bool suppressCards = player.folded && !player.human;
                composeCard(ui, id + ".cards.0", first, cardX, cardY,
                            cardWidth, cardHeight, true, suppressCards,
                            static_cast<float>(player.index) * 0.018f);
                composeCard(ui, id + ".cards.1", second, cardX + cardStep, cardY,
                            cardWidth, cardHeight, true, suppressCards,
                            static_cast<float>(player.index) * 0.018f
                                + motion::kCardStagger);
            }

            const float infoX = width * table_layout::kPlayerInfoXRatio;
            const float infoWidth = width * table_layout::kPlayerInfoWidthRatio;
            const float nameFont = fitTextFont(
                player.name, infoWidth,
                std::clamp(width * table_layout::kPlayerNameFontRatio,
                           table_layout::kPlayerNameFontMin,
                           table_layout::kPlayerNameFontMax),
                table_layout::kPlayerNameFontMin);
            const float detailFont = std::clamp(
                width * table_layout::kPlayerDetailFontRatio,
                table_layout::kPlayerDetailFontMin,
                table_layout::kPlayerDetailFontMax);
            std::string positionLabel =
                tr("Pos  ", "位置 ") + holdem::cli::positionText(player.position, state.chinese);
            std::string stackLabel = tr("Stack  ", "筹码 ") + std::to_string(player.chips);
            // "Committed" 在窄座位卡中必然越界；使用更短的 "Bet"，
            // 同时下方仍会按实际测量宽度做二次缩放。
            std::string committedLabel = tr("Bet  ", "投入 ") + std::to_string(player.committed);
            eui::Color stackColor = player.active ? kGold : kMuted;
            eui::Color committedColor = kGold;
            if (roomSeat != nullptr) {
                if (roomEmpty) {
                    positionLabel = tr("Seat ", "座位 ") + std::to_string(roomSeat->seat);
                    stackLabel.clear();
                    committedLabel.clear();
                } else if (roomSeat->sittingOut) {
                    positionLabel = tr("Sitting out", "坐出");
                    stackLabel.clear();
                    if (roomSeat->owner) committedLabel = tr("Owner", "房主");
                    else if (roomSeat->bot) committedLabel = tr("Bot", "机器人");
                    else committedLabel = roomSeat->connected ? tr("Online", "在线") : tr("Offline", "离线");
                } else {
                    positionLabel = roomSeat->ready ? tr("Ready", "已准备") : tr("Not ready", "未准备");
                    stackLabel = tr("Stack  ", "筹码 ") + std::to_string(player.chips);
                    if (roomSeat->owner) committedLabel = tr("Owner", "房主");
                    else if (roomSeat->bot) committedLabel = tr("Bot", "机器人");
                    else committedLabel = roomSeat->connected ? tr("Online", "在线") : tr("Offline", "离线");
                    committedColor = roomSeat->connected || roomSeat->bot
                        ? kGold : kRedHover;
                }
            }
            ui.text(id + ".name").position(
                    infoX, height * table_layout::kPlayerNameYRatio)
                .size(infoWidth, height * table_layout::kPlayerNameHeightRatio)
                .text(player.name)
                .fontSize(nameFont)
                .lineHeight(nameFont + table_layout::kPlayerFontLineHeightExtra)
                .color(roomEmpty ? kMuted : kText)
                .verticalAlign(eui::VerticalAlign::Center).build();
            ui.text(id + ".position").position(
                    infoX, height * table_layout::kPlayerPositionYRatio)
                .size(infoWidth, height * table_layout::kPlayerPositionHeightRatio)
                .text(positionLabel)
                .fontSize(fitTextFont(positionLabel, infoWidth, detailFont,
                                      table_layout::kPlayerDetailFontMin))
                .lineHeight(fitTextFont(positionLabel, infoWidth, detailFont,
                                        table_layout::kPlayerDetailFontMin)
                            + table_layout::kPlayerFontLineHeightExtra)
                .color(roomSeat != nullptr && !roomEmpty
                    ? (roomSeat->sittingOut ? kMuted
                       : (roomSeat->ready ? kGreenHover
                          : ((!roomSeat->connected && !roomSeat->bot)
                             ? kRedHover : kGold)))
                    : kMuted)
                .verticalAlign(eui::VerticalAlign::Center).build();
            ui.text(id + ".stack").position(
                    infoX, height * table_layout::kPlayerStackYRatio)
                .size(infoWidth, height * table_layout::kPlayerStackHeightRatio)
                .text(stackLabel)
                .fontSize(fitTextFont(stackLabel, infoWidth, detailFont,
                                      table_layout::kPlayerDetailFontMin))
                .lineHeight(fitTextFont(stackLabel, infoWidth, detailFont,
                                        table_layout::kPlayerDetailFontMin)
                            + table_layout::kPlayerFontLineHeightExtra)
                .color(stackColor)
                .transition(motion::kSeatHighlightDuration, core::Ease::OutCubic)
                .animate(core::AnimProperty::TextColor)
                .verticalAlign(eui::VerticalAlign::Center).build();
            ui.rect(id + ".committed.bg").position(
                    infoX, height * table_layout::kPlayerCommittedYRatio)
                .size(infoWidth, height * table_layout::kPlayerCommittedHeightRatio)
                .color(player.active
                    ? eui::Color{0.36f, 0.25f, 0.055f, 0.72f}
                    : eui::Color{0.055f, 0.085f, 0.068f, 0.48f})
                .radius(4.0f)
                .border(player.active ? 1.0f : 0.0f,
                        player.active ? kGold : eui::Color{0.0f, 0.0f, 0.0f, 0.0f})
                .transition(motion::kSeatHighlightDuration, core::Ease::OutCubic)
                .animate(core::AnimProperty::Color | core::AnimProperty::Border)
                .opacity(roomEmpty ? 0.0f : 1.0f)
                .build();
            ui.text(id + ".committed").position(
                    infoX, height * table_layout::kPlayerCommittedYRatio)
                .size(infoWidth, height * table_layout::kPlayerCommittedHeightRatio)
                .text(committedLabel)
                .fontSize(fitTextFont(committedLabel, infoWidth, detailFont,
                                      table_layout::kPlayerDetailFontMin))
                .lineHeight(fitTextFont(committedLabel, infoWidth, detailFont,
                                        table_layout::kPlayerDetailFontMin)
                            + table_layout::kPlayerFontLineHeightExtra)
                .color(committedColor)
                .verticalAlign(eui::VerticalAlign::Center).build();
            ui.rect(id + ".action.bg").position(
                    infoX, height * table_layout::kPlayerActionYRatio)
                .size(infoWidth, height * table_layout::kPlayerActionHeightRatio)
                .color({0.035f, 0.065f, 0.052f, 0.88f}).radius(6.0f).build();
            // 牌局进行中，这个文本框显示玩家最近一次操作；
            // round 结算后复用同一个区域显示牌型，kicker 独占第二行。
            SeatBottomText bottomText;
            if (roomSeat != nullptr) {
                if (roomEmpty) {
                    bottomText.primary = tr("Click to sit", "点击入座");
                } else if (roomSeat->sittingOut) {
                    bottomText.primary = tr("Sitting out", "坐出");
                    if (roomSeat->owner) bottomText.secondary = tr("Owner", "房主");
                    else if (roomSeat->bot) bottomText.secondary = tr("Bot", "机器人");
                } else {
                    bottomText.primary = roomSeat->ready ? tr("Ready", "已准备") : tr("Not ready", "未准备");
                    if (roomSeat->owner) bottomText.secondary = tr("Owner", "房主");
                    else if (roomSeat->bot) bottomText.secondary = tr("Bot", "机器人");
                    else if (!roomSeat->connected) bottomText.secondary = tr("Offline", "离线");
                }
            } else {
                bottomText = seatBottomText(player, showCards);
            }
            eui::Color actionColor = !showCards && player.folded ? kRedHover : kText;
            if (roomSeat != nullptr) {
                actionColor = roomEmpty ? kMuted
                    : (roomSeat->sittingOut ? kMuted
                       : (roomSeat->ready ? kGreenHover
                          : ((!roomSeat->connected && !roomSeat->bot)
                             ? kRedHover : kGold)));
            }
            const bool hasSecondaryLine = !bottomText.secondary.empty();
            const float actionY = height * table_layout::kPlayerActionYRatio;
            const float actionHeight = height * table_layout::kPlayerActionHeightRatio;
            const float primaryY = actionY
                + (hasSecondaryLine ? actionHeight * 0.03f : 0.0f);
            const float primaryHeight = actionHeight
                * (hasSecondaryLine ? 0.50f : 1.0f);
            float primaryFont = hasSecondaryLine
                ? std::max(10.0f, detailFont * 0.90f) : detailFont;
            // 牌型文本（如 "Full House: T over J"）比动作词长得多。
            // 在座位卡内按长度缩小，并允许无第二行时换行，避免被裁掉。
            if (roomSeat == nullptr && bottomText.primary.size() > 12) {
                primaryFont = std::max(12.0f, primaryFont * 0.80f);
            }
            ui.text(id + ".action").position(
                    infoX, primaryY)
                .size(infoWidth, primaryHeight)
                .text(bottomText.primary).fontSize(primaryFont)
                .lineHeight(primaryFont + 1.0f)
                .wrap(roomSeat == nullptr && !hasSecondaryLine)
                .color(actionColor)
                .horizontalAlign(eui::HorizontalAlign::Center)
                .verticalAlign(eui::VerticalAlign::Center).build();
            const float secondaryFont = std::max(9.0f, detailFont * 0.78f);
            ui.text(id + ".action.kicker").position(
                    infoX, actionY + actionHeight * 0.49f)
                .size(infoWidth, actionHeight * 0.48f)
                .text(bottomText.secondary).fontSize(secondaryFont)
                .lineHeight(secondaryFont + 1.0f)
                .color(kMuted).opacity(hasSecondaryLine ? 1.0f : 0.0f)
                .horizontalAlign(eui::HorizontalAlign::Center)
                .verticalAlign(eui::VerticalAlign::Center).build();

            // Bot 思考提示始终保留三个稳定的 dot 元素；进入思考状态时
            // 依次淡入并上移，退出时反向淡出，不需要自建循环或计时器。
            const float thinkingWidth = std::min(64.0f, width * 0.25f);
            const float thinkingHeight = std::max(12.0f, height * 0.085f);
            const float dotSize = std::max(3.0f, thinkingHeight * 0.34f);
            const float dotGap = dotSize * 0.72f;
            const float dotsWidth = dotSize * 3.0f + dotGap * 2.0f;
            const float dotsX = (thinkingWidth - dotsWidth) * 0.5f;
            ui.stack(id + ".thinking")
                .position(width * 0.5f - thinkingWidth * 0.5f,
                          -thinkingHeight * 0.82f)
                .size(thinkingWidth, thinkingHeight)
                .opacity(botThinking ? 1.0f : 0.0f)
                .translateY(botThinking ? 0.0f : 4.0f)
                .transition(motion::kThinkingDuration, core::Ease::OutCubic)
                .animate(core::AnimProperty::Opacity | core::AnimProperty::Transform)
                .content([&] {
                    ui.rect(id + ".thinking.bg")
                        .size(thinkingWidth, thinkingHeight)
                        .color({0.035f, 0.055f, 0.045f, 0.92f})
                        .radius(thinkingHeight * 0.5f).border(1.0f, kGold).build();
                    for (int dot = 0; dot < 3; ++dot) {
                        const core::Transition dotTransition = core::Transition::make(
                                motion::kThinkingDuration, core::Ease::OutBack)
                            .delay(static_cast<float>(dot) * 0.055f)
                            .animate(core::AnimProperty::Opacity
                                     | core::AnimProperty::Transform);
                        ui.rect(id + ".thinking.dot." + std::to_string(dot))
                            .position(dotsX + static_cast<float>(dot) * (dotSize + dotGap),
                                      (thinkingHeight - dotSize) * 0.5f)
                            .size(dotSize, dotSize).color(kGold)
                            .radius(dotSize * 0.5f)
                            .opacity(botThinking ? 0.55f + 0.20f * dot : 0.0f)
                            .translateY(botThinking ? 0.0f : dotSize * 0.7f)
                            .transition(dotTransition).build();
                    }
                }).build();

            if (dealer) {
                const float dealerSize = width * table_layout::kDealerSizeRatio;
                ui.rect(id + ".dealer.bg").position(
                        width - dealerSize * table_layout::kDealerRightOffsetRatio,
                        -dealerSize * table_layout::kDealerTopOffsetRatio)
                    .size(dealerSize, dealerSize).color(kGold).radius(dealerSize * 0.5f)
                    .border(1.0f, kText).zIndex(30).build();
                ui.text(id + ".dealer.text").position(
                        width - dealerSize * table_layout::kDealerRightOffsetRatio,
                        -dealerSize * table_layout::kDealerTopOffsetRatio)
                    .size(dealerSize, dealerSize).text("D")
                    .fontSize(dealerSize * 0.50f).lineHeight(dealerSize * 0.62f)
                    .color(kBackground).horizontalAlign(eui::HorizontalAlign::Center)
                    .verticalAlign(eui::VerticalAlign::Center).zIndex(30).build();
            }

            if (actionTimeFraction >= 0.0f) {
                // 沿信息框自身的圆角矩形边界生成细密路径段：
                // 从上方中点顺时针铺满，时间减少时缺口从中点逆时针扩张，
                // 最后收束回上方中点。这样进度条与信息框完全贴合，
                // 而不是外扩一圈直角边框。
                const float fraction = std::clamp(actionTimeFraction, 0.0f, 1.0f);
                const eui::Color timerColor = fraction > 0.5f
                    ? kGreenHover
                    : (fraction > 0.2f ? kGold : kRedHover);
                const float thickness = 3.0f;
                const float inset = thickness * 0.5f;
                const float left = inset;
                const float top = inset;
                const float right = width - inset;
                const float bottom = height - inset;
                const float outerRadius = std::min(
                    9.0f, std::min(width, height) * 0.25f);
                const float radius = std::max(0.0f, outerRadius - inset);
                const float pi = 3.14159265358979323846f;
                struct TimerPiece {
                    float startX;
                    float startY;
                    float angle;
                    float length;
                };
                std::vector<TimerPiece> pieces;
                const auto addLine = [&](float x0, float y0,
                                         float x1, float y1) {
                    const float dx = x1 - x0;
                    const float dy = y1 - y0;
                    const float length = std::sqrt(dx * dx + dy * dy);
                    const int count = std::max(
                        1, static_cast<int>(std::ceil(length / 12.0f)));
                    const float angle = std::atan2(dy, dx);
                    for (int i = 0; i < count; ++i) {
                        const float t = static_cast<float>(i)
                            / static_cast<float>(count);
                        pieces.push_back({x0 + dx * t, y0 + dy * t,
                                          angle, length
                                              / static_cast<float>(count)});
                    }
                };
                const auto addArc = [&](float cx, float cy, float r,
                                        float from, float to) {
                    constexpr int kSteps = 6;
                    const float step = (to - from) / static_cast<float>(kSteps);
                    for (int i = 0; i < kSteps; ++i) {
                        const float mid = from
                            + (static_cast<float>(i) + 0.5f) * step;
                        const float startAngle = mid - step * 0.5f;
                        pieces.push_back({
                            cx + r * std::cos(startAngle),
                            cy + r * std::sin(startAngle),
                            mid + pi * 0.5f,
                            std::max(0.5f, r * std::abs(step)),
                        });
                    }
                };

                const float centerX = width * 0.5f;
                addLine(centerX, top, right - radius, top);
                addArc(right - radius, top + radius, radius, -pi * 0.5f, 0.0f);
                addLine(right, top + radius, right, bottom - radius);
                addArc(right - radius, bottom - radius, radius, 0.0f, pi * 0.5f);
                addLine(right - radius, bottom, left + radius, bottom);
                addArc(left + radius, bottom - radius, radius,
                       pi * 0.5f, pi);
                addLine(left, bottom - radius, left, top + radius);
                addArc(left + radius, top + radius, radius, pi, pi * 1.5f);
                addLine(left + radius, top, centerX, top);

                float perimeter = 0.0f;
                for (const TimerPiece& piece : pieces) {
                    perimeter += piece.length;
                }
                float remaining = perimeter * fraction;
                for (std::size_t i = 0; i < pieces.size(); ++i) {
                    if (remaining <= 0.01f) break;
                    const TimerPiece& piece = pieces[i];
                    const float used = std::min(remaining, piece.length);
                    const float dirX = std::cos(piece.angle);
                    const float dirY = std::sin(piece.angle);
                    const float centerPieceX = piece.startX + dirX * used * 0.5f;
                    const float centerPieceY = piece.startY + dirY * used * 0.5f;
                    if (used > 0.4f) {
                        // 轻微重叠避免旋转小段之间出现抗锯齿缝隙。
                        const float drawLength = used + 1.0f;
                        ui.rect(id + ".timer." + std::to_string(i))
                            .position(centerPieceX - drawLength * 0.5f,
                                      centerPieceY - thickness * 0.5f)
                            .size(drawLength, thickness)
                            .rotate(piece.angle)
                            .transformOrigin(0.5f, 0.5f)
                            .color(timerColor)
                            .radius(0.5f)
                            .zIndex(25).build();
                    }
                    remaining -= used;
                }
            }

            if (onActivate) {
                ui.rect(id + ".hit")
                    .size(width, height)
                    .color({0.0f, 0.0f, 0.0f, 0.0f})
                    .zIndex(20).interactive()
                    .onClick(onActivate).build();
            }
        }).build();
}

void composeCommunity(eui::Ui& ui, const TableSnapshot& table,
                      const RoundResult& result,
                      const std::vector<PlayerSnapshot>& players,
                      float stageWidth, float stageHeight) {
    const float cardWidth = std::min(
        stageWidth * table_layout::kCommunityCardWidthRatio,
        stageHeight * table_layout::kCommunityCardHeightLimitRatio);
    const float cardHeight = cardWidth * table_layout::kCardHeightToWidth;
    const float cardGap = cardWidth * table_layout::kCommunityCardGapRatio;
    const float cardsWidth = cardWidth * 5.0f + cardGap * 4.0f;
    const float cardsX = (stageWidth - cardsWidth) * 0.5f;
    const float cardsY = stageHeight * 0.5f
        - cardHeight * table_layout::kCommunityVerticalOffsetRatio;

    for (int i = 0; i < 5; ++i) {
        const CardSnapshot* card = i < static_cast<int>(table.publicCards.size())
            && table.publicCards[static_cast<size_t>(i)].visible
            ? &table.publicCards[static_cast<size_t>(i)] : nullptr;
        composeCard(ui, "game.board.cards." + std::to_string(i), card,
                    cardsX + static_cast<float>(i) * (cardWidth + cardGap), cardsY,
                    cardWidth, cardHeight, false, false,
                    static_cast<float>(i) * motion::kCardStagger);
    }

    std::string potText = table.sidePots.size() > 1
        ? tr("Total pot  ", "总底池  ") + std::to_string(table.pot) + "  |  "
            + std::to_string(table.sidePots.size()) + tr(" side pots", " 个边池")
        : tr("Pot  ", "底池  ") + std::to_string(table.pot);
    // 结算态复用原 Pot 徽章展示获奖玩家及其分配到的筹码，
    // 不再在公共牌下方额外创建结果框。
    if (result.settled)
        potText += "  ->  " + roundWinnersText(result, players);
    const float badgeWidth = cardWidth * table_layout::kPotBadgeWidthRatio;
    const float badgeHeight = cardHeight * table_layout::kPotBadgeHeightRatio;
    ui.stack("game.pot.badge")
        .position(stageWidth * 0.5f - badgeWidth * 0.5f,
                  cardsY + cardHeight + cardHeight * table_layout::kPotBadgeGapRatio)
        .size(badgeWidth, badgeHeight)
        .content([&] {
            ui.rect("game.pot.badge.bg").size(badgeWidth, badgeHeight)
                .color({0.025f, 0.11f, 0.065f, 0.92f}).radius(badgeHeight * 0.5f)
                .border(1.0f, kGold).build();
            text(ui, "game.pot.badge.text", potText, badgeWidth, badgeHeight,
                 result.settled
                     ? std::clamp(cardWidth * 0.19f, 18.0f, 28.0f)
                     : std::clamp(cardWidth * 0.26f, 20.0f, 32.0f),
                 kGold, eui::HorizontalAlign::Center);
        }).build();
}

void composeChipFlight(eui::Ui& ui, const PlayerSnapshot& player,
                       float seatX, float seatY, float seatWidth, float seatHeight,
                       float potRightX, float potCenterY) {
    const bool flying = player.index >= 0
        && player.index < static_cast<int>(state.chipFlightAmounts.size())
        && state.chipFlightAmounts[static_cast<size_t>(player.index)] > 0;
    const int amount = flying
        ? state.chipFlightAmounts[static_cast<size_t>(player.index)] : 0;
    const float tokenWidth = std::clamp(seatWidth * 0.17f, 32.0f, 52.0f);
    const float tokenHeight = std::clamp(seatHeight * 0.12f, 15.0f, 22.0f);
    const float startX = seatX
        + seatWidth * (table_layout::kPlayerInfoXRatio
            + table_layout::kPlayerInfoWidthRatio * 0.5f)
        - tokenWidth * 0.5f;
    const float startY = seatY
        + seatHeight * (table_layout::kPlayerCommittedYRatio
            + table_layout::kPlayerCommittedHeightRatio * 0.5f)
        - tokenHeight * 0.5f;
    // 增量提示停在 Pot 徽章右侧，避免覆盖徽章内原有的底池文字。
    // 间距跟随提示框宽度缩放，在不同窗口尺寸下保持相近的视觉比例。
    const float potTokenGap = std::clamp(tokenWidth * 0.18f, 6.0f, 10.0f);
    const float targetX = flying ? potRightX + potTokenGap : startX;
    const float targetY = flying ? potCenterY - tokenHeight * 0.5f : startY;
    const core::Transition flightTransition = core::Transition::make(
            flying ? motion::kChipFlightDuration : 0.0f,
            core::Ease::InOutCubic)
        .animate(core::AnimProperty::Frame | core::AnimProperty::Opacity
                 | core::AnimProperty::Transform);
    const std::string id = "game.seat." + std::to_string(player.index)
        + ".chips.flight";

    // 平时筹码标记以透明状态停在玩家投入区域；检测到 committed 增量后，
    // 同一个稳定元素移动到 Pot。下一次 compose 会在不可见状态瞬时复位。
    auto flightStack = ui.stack(id);
    flightStack
        .position(targetX, targetY).size(tokenWidth, tokenHeight)
        .opacity(flying ? 0.96f : 0.0f)
        .scale(flying ? 0.78f : 1.0f)
        .transformOrigin(0.5f, 0.5f).zIndex(30)
        .transition(flightTransition)
        .animate(core::AnimProperty::Frame | core::AnimProperty::Opacity
                 | core::AnimProperty::Transform);
    if (flying) {
        flightStack.onTimer(
            motion::kChipFlightDuration + 0.06f,
            [playerIndex = player.index, amount] {
                if (playerIndex < 0
                    || playerIndex >= static_cast<int>(state.chipFlightAmounts.size())
                    || state.chipFlightAmounts[static_cast<size_t>(playerIndex)] != amount) {
                    return;
                }
                state.chipFlightAmounts[static_cast<size_t>(playerIndex)] = 0;
                app::requestUpdate();
            });
    }
    flightStack.content([&] {
            ui.rect(id + ".bg")
                .size(tokenWidth, tokenHeight).color(kGold)
                .radius(tokenHeight * 0.5f)
                .border(1.0f, {0.98f, 0.88f, 0.56f, 0.92f})
                .shadow(10.0f, 0.0f, 2.0f, {0.0f, 0.0f, 0.0f, 0.34f})
                .build();
            ui.text(id + ".text")
                .size(tokenWidth, tokenHeight)
                .text("+" + std::to_string(amount))
                .fontSize(std::clamp(tokenHeight * 0.54f, 9.0f, 12.0f))
                .lineHeight(tokenHeight * 0.72f).color(kBackground)
                .horizontalAlign(eui::HorizontalAlign::Center)
                .verticalAlign(eui::VerticalAlign::Center).build();
        }).build();
}

void composeTableStage(eui::Ui& ui, const ControllerView& view,
                       float x, float y, float width, float height) {
    ui.stack("game.table.stage")
        .position(x, y).size(width, height)
        .content([&] {
            const float tableX = width * table_layout::kTableXRatio;
            const float tableY = height * table_layout::kTableYRatio;
            const float tableWidth = width * table_layout::kTableWidthRatio;
            const float tableHeight = height * table_layout::kTableHeightRatio;
            ui.rect("game.table.shadow")
                .position(tableX - 10.0f, tableY + 8.0f)
                .size(tableWidth + 20.0f, tableHeight + 18.0f)
                .color({0.025f, 0.055f, 0.038f, 1.0f})
                .radius(tableHeight * 0.5f).build();
            ui.rect("game.table.rail")
                .position(tableX - 6.0f, tableY - 6.0f)
                .size(tableWidth + 12.0f, tableHeight + 12.0f)
                .color(kFeltEdge).radius(tableHeight * 0.5f)
                .border(6.0f, {0.22f, 0.13f, 0.065f, 1.0f}).build();
            ui.rect("game.table.felt")
                .position(tableX, tableY).size(tableWidth, tableHeight)
                .color(kFelt).radius(tableHeight * 0.5f)
                .border(2.0f, {0.20f, 0.64f, 0.37f, 0.58f}).build();

            composeCommunity(ui, view.table, view.roundResult, view.table.players,
                             width, height);

            const float communityCardWidth = std::min(
                width * table_layout::kCommunityCardWidthRatio,
                height * table_layout::kCommunityCardHeightLimitRatio);
            const float communityCardHeight = communityCardWidth
                * table_layout::kCardHeightToWidth;
            const float communityCardsY = height * 0.5f
                - communityCardHeight * table_layout::kCommunityVerticalOffsetRatio;
            const float potBadgeHeight = communityCardHeight
                * table_layout::kPotBadgeHeightRatio;
            const float potBadgeWidth = communityCardWidth
                * table_layout::kPotBadgeWidthRatio;
            const float potRightX = width * 0.5f + potBadgeWidth * 0.5f;
            const float potCenterY = communityCardsY + communityCardHeight
                + communityCardHeight * table_layout::kPotBadgeGapRatio
                + potBadgeHeight * 0.5f;
            const float potBadgeBottom = communityCardsY + communityCardHeight
                + communityCardHeight * table_layout::kPotBadgeGapRatio
                + potBadgeHeight;
            const int count = static_cast<int>(view.table.players.size());
            const float ratioWidth = width
                * (count >= table_layout::kCrowdedPlayerCount
                    ? table_layout::kCrowdedSeatWidthRatio
                    : table_layout::kNormalSeatWidthRatio);
            const float heightLimitedWidth = height
                * table_layout::kSeatMaxHeightRatio
                / table_layout::kSeatHeightToWidth;
            const float seatWidth = std::clamp(
                std::min(ratioWidth, heightLimitedWidth),
                table_layout::kSeatMinWidth,
                table_layout::kSeatMaxWidth);
            const float seatHeight = seatWidth * table_layout::kSeatHeightToWidth;
            const float radiusX = std::min(
                width * table_layout::kSeatRadiusXRatio,
                width * 0.5f - seatWidth * table_layout::kSeatHorizontalEdgeReserve);
            const float radiusY = std::min(
                height * table_layout::kSeatRadiusYRatio,
                height * 0.5f - seatHeight * table_layout::kSeatVerticalEdgeReserve);
            const float centerX = width * 0.5f;
            const float centerY = height * table_layout::kSeatCenterYRatio;
            for (const PlayerSnapshot& player : view.table.players) {
                const int relative = (player.index - view.table.humanPlayerIndex + count) % count;
                const float angle = kPi * 0.5f
                    + 2.0f * kPi * static_cast<float>(relative) / static_cast<float>(count);

                float offsetX = 0.0f;
                float offsetY = 0.0f;
                if (count == 9) {
                    switch (relative) {
                    case 1:
                        offsetX = -width * table_layout::kNineSeatLowerSideOutwardXRatio;
                        offsetY = height * table_layout::kNineSeatLowerSideDownYRatio;
                        break;
                    case 3:
                        offsetX = -width * table_layout::kNineSeatUpperCornerOutwardXRatio;
                        offsetY = -height * table_layout::kNineSeatUpperCornerUpYRatio;
                        break;
                    case 6:
                        offsetX = width * table_layout::kNineSeatUpperCornerOutwardXRatio;
                        offsetY = -height * table_layout::kNineSeatUpperCornerUpYRatio;
                        break;
                    case 8:
                        offsetX = width * table_layout::kNineSeatLowerSideOutwardXRatio;
                        offsetY = height * table_layout::kNineSeatLowerSideDownYRatio;
                        break;
                    default:
                        break;
                    }
                }

                const float seatX = std::clamp(
                    centerX + radiusX * std::cos(angle) - seatWidth * 0.5f + offsetX,
                    2.0f, width - seatWidth - 2.0f);
                float seatY = std::clamp(
                    centerY + radiusY * std::sin(angle) - seatHeight * 0.5f + offsetY,
                    2.0f, height - seatHeight - 2.0f);
                // 底部本人座位位于牌桌正下方；小屏上它可能盖住底池徽章，
                // 将本人座位压到徽章下方，其他座位保持椭圆布局。
                if (relative == 0) {
                    seatY = std::min(height - seatHeight - 2.0f,
                                     std::max(seatY, potBadgeBottom + 6.0f));
                }
                float actionTimeFraction = -1.0f;
                if (state.onlineActive && player.human
                    && view.state == ControllerState::WaitingForHuman) {
                    actionTimeFraction = remote.actionTimeFraction();
                }
                composeSeat(ui, player, player.index == view.table.dealerIndex,
                            isRoundWinner(view.roundResult, player.index),
                            view.table.roundSettled
                                && (player.human || !player.folded),
                            view.state == ControllerState::BotThinking
                                && player.active && !player.human,
                            seatX, seatY, seatWidth, seatHeight,
                            nullptr, {}, actionTimeFraction);
                composeChipFlight(ui, player, seatX, seatY, seatWidth, seatHeight,
                                  potRightX, potCenterY);
            }
        }).build();
}

int raiseAmountFromSlider(float value, int minimum, int maximum) {
    if (maximum <= minimum) return minimum;
    const float normalized = std::clamp(value, 0.0f, 1.0f);
    return minimum + static_cast<int>(std::lround(
        std::pow(normalized, action_layout::kRaiseCurveExponent)
            * static_cast<float>(maximum - minimum)));
}

float raiseSliderValue(int amount, int minimum, int maximum) {
    if (maximum <= minimum) return 1.0f;
    const float normalized = std::clamp(
        static_cast<float>(amount - minimum) / static_cast<float>(maximum - minimum),
        0.0f, 1.0f);
    return std::clamp(
        std::pow(normalized, 1.0f / action_layout::kRaiseCurveExponent),
        0.0f, 1.0f);
}

int raiseAmountFromWheel(int amount, int minimum, int maximum,
                         int direction, int notches) {
    int adjusted = std::clamp(amount, minimum, maximum);
    const float positionStep = 1.0f
        / static_cast<float>(action_layout::kRaiseWheelStepsPerRange);
    for (int notch = 0; notch < notches; ++notch) {
        const float currentPosition = raiseSliderValue(adjusted, minimum, maximum);
        const float nextPosition = std::clamp(
            currentPosition + static_cast<float>(direction) * positionStep,
            0.0f, 1.0f);
        const int mapped = raiseAmountFromSlider(nextPosition, minimum, maximum);
        if (direction > 0)
            adjusted = std::min(maximum, std::max(adjusted + 1, mapped));
        else
            adjusted = std::max(minimum, std::min(adjusted - 1, mapped));
    }
    return adjusted;
}

void composeRaiseSlider(eui::Ui& ui, const DecisionRequest& decision,
                        bool enabled, float width) {
    const std::string id = "game.action.raise.slider";
    const float height = action_layout::kRaiseSliderHeight;

    if (!enabled) {
        ui.stack(id).size(width, height).content([&] {
            ui.rect(id + ".disabled.track")
                .position(0.0f, height * 0.30f).size(width, height * 0.16f)
                .color(kSurfaceRaised).radius(height * 0.08f).build();
            text(ui, id + ".disabled.text", tr("Raise unavailable", "无法加注"), width, height,
                 13.0f, kMuted, eui::HorizontalAlign::Center);
        }).build();
        return;
    }

    const int minimum = decision.minRaise;
    const int maximum = decision.maxRaise;
    state.raiseAmount = std::clamp(state.raiseAmount, minimum, maximum);

    const float value = raiseSliderValue(state.raiseAmount, minimum, maximum);
    const float trackHeight = std::max(
        3.0f, height * action_layout::kRaiseSliderTrackHeightRatio);
    const float trackY = height * 0.38f;
    const float knobSize = std::max(
        14.0f, height * action_layout::kRaiseSliderKnobHeightRatio);
    const bool adjustable = maximum > minimum;

    const float knobTravel = std::max(0.0f, width - knobSize);
    const float knobX = std::clamp(
        width * value - knobSize * 0.5f, 0.0f, knobTravel);

    ui.stack(id)
        .size(width, height)
        .content([&] {
            // 非线性映射提示：阶梯和滑轨完全等宽。每一级高度使用与数值
            // 映射相同的幂函数，因此左侧缓慢、右侧陡峭；颜色同步由浅至深。
            // 该图形仅作视觉说明，不参与交互命中测试。
            const float guideHeight = height * action_layout::kRaiseGuideHeightRatio;
            const float guideY = 1.0f;
            const float totalGap = action_layout::kRaiseGuideGap
                * static_cast<float>(action_layout::kRaiseGuideSteps - 1);
            const float stepWidth = std::max(
                1.0f,
                (width - totalGap)
                    / static_cast<float>(action_layout::kRaiseGuideSteps));
            const eui::Color lightGold{0.98f, 0.88f, 0.58f, 0.34f};
            const eui::Color deepAmber{0.58f, 0.29f, 0.035f, 0.92f};
            for (int step = 0; step < action_layout::kRaiseGuideSteps; ++step) {
                const float progress = static_cast<float>(step + 1)
                    / static_cast<float>(action_layout::kRaiseGuideSteps);
                const float curved = std::pow(
                    progress, action_layout::kRaiseCurveExponent);
                const float stepHeight = 1.5f
                    + (guideHeight - 1.5f) * curved;
                const float shade = std::pow(progress, 1.20f);
                const eui::Color stepColor{
                    lightGold.r + (deepAmber.r - lightGold.r) * shade,
                    lightGold.g + (deepAmber.g - lightGold.g) * shade,
                    lightGold.b + (deepAmber.b - lightGold.b) * shade,
                    lightGold.a + (deepAmber.a - lightGold.a) * shade,
                };
                const float stepX = static_cast<float>(step)
                    * (stepWidth + action_layout::kRaiseGuideGap);
                ui.rect(id + ".curve.step." + std::to_string(step))
                    .position(stepX, guideY + guideHeight - stepHeight)
                    .size(stepWidth, stepHeight)
                    .color(stepColor).radius(std::min(2.0f, stepWidth * 0.20f))
                    .build();
            }
            ui.rect(id + ".track")
                .position(0.0f, trackY).size(width, trackHeight)
                .color(kSurfaceRaised).radius(trackHeight * 0.5f).build();
            ui.rect(id + ".fill")
                .position(0.0f, trackY).size(width * value, trackHeight)
                .color(kGold).radius(trackHeight * 0.5f).build();
            ui.rect(id + ".knob")
                .position(knobX, trackY + (trackHeight - knobSize) * 0.5f)
                .size(knobSize, knobSize).color(kText).radius(knobSize * 0.5f)
                .shadow(10.0f, 0.0f, 3.0f, {0.82f, 0.60f, 0.17f, 0.24f}).build();

            const float labelY = height * 0.52f;
            const float labelHeight = height * 0.45f;
            ui.text(id + ".minimum").position(0.0f, labelY)
                .size(width * 0.25f, labelHeight)
                .text(std::to_string(minimum)).fontSize(14.0f).lineHeight(18.0f)
                .color(kMuted).verticalAlign(eui::VerticalAlign::Center).build();
            ui.text(id + ".current").position(width * 0.25f, labelY)
                .size(width * 0.50f, labelHeight)
                .text(std::to_string(state.raiseAmount)).fontSize(18.0f).lineHeight(22.0f)
                .color(kGold).horizontalAlign(eui::HorizontalAlign::Center)
                .verticalAlign(eui::VerticalAlign::Center).build();
            ui.text(id + ".maximum").position(width * 0.75f, labelY)
                .size(width * 0.25f, labelHeight)
                .text(std::to_string(maximum)).fontSize(14.0f).lineHeight(18.0f)
                .color(kMuted).horizontalAlign(eui::HorizontalAlign::Right)
                .verticalAlign(eui::VerticalAlign::Center).build();

            if (adjustable) {
                ui.rect(id + ".hit")
                    .size(width, height).color({0.0f, 0.0f, 0.0f, 0.0f})
                    .zIndex(10).interactive()
                    .onPress([minimum, maximum](const core::PointerEvent& event,
                                                const core::Rect& bounds) {
                        if (bounds.width <= 0.0f) return;
                        const float position = std::clamp(
                            static_cast<float>((event.x - bounds.x) / bounds.width),
                            0.0f, 1.0f);
                        state.raiseDragStartValue = position;
                        state.raiseDragWidth = bounds.width;
                        requestFirstRaiseInteractionFullPaint();
                        state.raiseAmount = raiseAmountFromSlider(
                            position, minimum, maximum);
                    })
                    .onDrag([minimum, maximum](const core::dsl::DragEvent& event) {
                        if (state.raiseDragWidth <= 0.0f) return;
                        const float position = std::clamp(
                            state.raiseDragStartValue
                                + static_cast<float>(event.totalX)
                                    / state.raiseDragWidth,
                            0.0f, 1.0f);
                        requestFirstRaiseInteractionFullPaint();
                        state.raiseAmount = raiseAmountFromSlider(
                            position, minimum, maximum);
                    })
                    .onScroll([minimum, maximum](const core::ScrollEvent& event) {
                        if (std::fabs(event.y) <= 0.001) return;
                        requestFirstRaiseInteractionFullPaint();
                        const int notches = std::clamp(
                            static_cast<int>(std::lround(std::fabs(event.y))),
                            1, action_layout::kRaiseWheelMaxNotches);
                        const int direction = event.y > 0.0 ? 1 : -1;
                        state.raiseAmount = raiseAmountFromWheel(
                            state.raiseAmount, minimum, maximum, direction, notches);
                    }).build();
            }
        }).build();
}

void humanActions(eui::Ui& ui, const ControllerView& view, float width) {
    const DecisionRequest& decision = view.table.decision;
    const bool canFold = hasAction(decision, FOLD);
    const bool canCall = hasAction(decision, CALL);
    const bool canRaise = hasAction(decision, RAISE);
    // 缩短 Raise 控件，避免在宽屏下吞掉整行操作区；剩余空间由行布局留白。
    const float raiseControlWidth = std::clamp(width * 0.22f, 230.0f, 380.0f);

    ui.row("game.actions")
        .size(width, 64.0f).gap(10.0f)
        .alignItems(eui::Align::CENTER).justifyContent(eui::Align::CENTER)
        .content([&] {
            text(ui, "game.action.prompt", tr("Your action", "你的行动"), 124.0f, 52.0f, 18.0f, kGold);
            const std::string foldLabel = tr("Fold", "弃牌");
            const std::string callLabel = decision.chipsToCall == 0
                ? tr("Check", "过牌")
                : tr("Call ", "跟注 ") + std::to_string(decision.chipsToCall);
            const std::string raiseLabel = state.raiseAmount == decision.maxRaise
                ? tr("All-in", "全下")
                : tr("Raise ", "加注 ") + std::to_string(state.raiseAmount);
            components::button(ui, "game.action.fold")
                .size(112.0f, 52.0f).text(foldLabel)
                .fontSize(buttonFontFor(foldLabel, 112.0f, 52.0f)).radius(6.0f)
                .colors(kRed, kRedHover, kRedPressed).disabled(!canFold)
                .onClick([] { activeFrontend().submitHumanAction({FOLD, 0}); }).build();
            components::button(ui, "game.action.call")
                .size(150.0f, 52.0f)
                .text(callLabel)
                .fontSize(buttonFontFor(callLabel, 150.0f, 52.0f))
                .radius(6.0f).colors(kGreen, kGreenHover, kGreenPressed)
                .disabled(!canCall)
                .onClick([] { activeFrontend().submitHumanAction({CALL, 0}); }).build();
            composeRaiseSlider(ui, decision, canRaise, raiseControlWidth);
            components::button(ui, "game.action.raise")
                .size(150.0f, 52.0f)
                .text(raiseLabel)
                .fontSize(buttonFontFor(raiseLabel, 150.0f, 52.0f))
                .radius(6.0f).colors(kGold, kGoldHover, kGoldPressed)
                .disabled(!canRaise)
                .onClick([] { activeFrontend().submitHumanAction({RAISE, state.raiseAmount}); }).build();
        }).build();
}

void returnToSetup() {
    if (state.onlineActive) {
        state.onlineShowTable = false;
        // 牌桌与房间使用两套完全不同的全屏布局；只请求增量更新会留下
        // 上一帧的牌桌/座位残影，Android 上尤其明显。
        app::detail::requestFullPaint();
        app::requestUpdate();
        return;
    }
    controller.returnToSetup();
    state.botTaskPending = false;
    holdem::gui::requestPresentation(
        holdem::gui::Presentation::Setup,
        kSetupWidth,
        kSetupHeight);
}

void nextRound() {
    if (activeFrontend().nextRound()) {
        state.decisionPlayer = -1;
    }
}

void roundActions(eui::Ui& ui, const ControllerView& view, float width) {
    // 左：Next；中：状态文本；右：Room。旧布局让状态文本从按钮下方
    // 开始，文字会压在 Next 按钮上。
    const float nextX = std::clamp(
        width * 0.30f, 110.0f, std::max(110.0f, width - 520.0f));
    const float roomX = std::max(0.0f, width - 172.0f);
    const float statusX = std::max(nextX + 200.0f, width * 0.44f);
    const float statusWidth = std::max(0.0f, roomX - statusX - 12.0f);
    if (state.onlineActive) {
        const holdem::client::RemoteView remoteView = remote.snapshot();
        const bool owner = isRoomOwner(remoteView);
        const bool canNext = owner && remoteView.room.has_value()
            && remoteView.room->phase == holdem::protocol::RoomPhase::Settled
            && roomCanStart(*remoteView.room);
        ui.stack("game.round.actions")
            .size(width, 64.0f)
            .content([&] {
                const std::string nextLabel = tr("Next hand", "下一手");
                const std::string roomLabel = tr("Room", "房间");
                if (canNext) {
                    components::button(ui, "game.round.next")
                        .position(nextX, 0.0f)
                        .size(180.0f, 52.0f).text(nextLabel)
                        .fontSize(buttonFontFor(nextLabel, 180.0f, 52.0f)).radius(6.0f)
                        .colors(kGreen, kGreenHover, kGreenPressed)
                        .onClick([] { remote.nextHand(); }).build();
                }
                components::button(ui, "game.round.room")
                    .position(roomX, 0.0f)
                    .size(160.0f, 52.0f).text(roomLabel)
                    .fontSize(buttonFontFor(roomLabel, 160.0f, 52.0f)).radius(6.0f)
                    .theme(components::theme::dark(), false)
                    .onClick([] {
                        state.onlineShowTable = false;
                        app::detail::requestFullPaint();
                        app::requestUpdate();
                    }).build();
                ui.text("game.round.done")
                    .position(statusX, 0.0f)
                    .size(statusWidth, 52.0f)
                    .text(canNext ? tr("Result shown on table", "结果已显示在牌桌")
                                  : tr("Waiting for the next hand...", "等待下一手……"))
                    .fontSize(16.0f).lineHeight(20.0f).color(kGreenHover)
                    .verticalAlign(eui::VerticalAlign::Center).build();
            }).build();
        return;
    }

    ui.stack("game.round.actions")
        .size(width, 64.0f)
        .content([&] {
            if (!view.table.roundSettled) {
                ui.text("game.round.done").position(statusX, 0.0f)
                    .size(statusWidth, 52.0f).text(tr("Settling result...", "正在结算……"))
                    .fontSize(16.0f).lineHeight(20.0f).color(kGold)
                    .verticalAlign(eui::VerticalAlign::Center).build();
            } else {
                const std::string nextLabel = tr("Next round", "下一局");
                components::button(ui, "game.round.next")
                    .position(nextX, 0.0f)
                    .size(180.0f, 52.0f).text(nextLabel)
                    .fontSize(buttonFontFor(nextLabel, 180.0f, 52.0f)).radius(6.0f)
                    .colors(kGreen, kGreenHover, kGreenPressed)
                    .onClick(nextRound).build();
                ui.text("game.round.done").position(statusX, 0.0f)
                    .size(statusWidth, 52.0f).text(tr("Result shown on table", "结果已显示在牌桌"))
                    .fontSize(16.0f).lineHeight(20.0f).color(kGreenHover)
                    .verticalAlign(eui::VerticalAlign::Center).build();
            }
        }).build();
}

void composeGameCanvas(eui::Ui& ui, const eui::Screen& screen, const ControllerView& view) {
    if (screen.width <= screen.height) {
        ui.stack("game.orientation.pending")
            .size(screen.width, screen.height)
            .content([&] {
                ui.rect("game.orientation.background")
                    .size(screen.width, screen.height)
                    .color({0.025f, 0.070f, 0.045f, 1.0f}).build();
                text(ui, "game.orientation.brand", "Bot or Fold",
                     screen.width, screen.height, 24.0f, kMuted,
                     eui::HorizontalAlign::Center);
            }).build();
        return;
    }

    syncRaiseAmount(view);
    const float shellWidth = std::max(
        table_layout::kShellMinWidth,
        screen.width * table_layout::kShellWidthRatio);
    const float shellHeight = std::max(
        table_layout::kShellMinHeight,
        screen.height * table_layout::kShellHeightRatio);
    const float innerWidth = shellWidth - table_layout::kShellPadding * 2.0f;
    const float stageY = table_layout::kShellPadding
        + table_layout::kHeaderHeight + table_layout::kSectionGap;
    const float stageHeight = shellHeight
        - table_layout::kShellPadding * 2.0f
        - table_layout::kHeaderHeight
        - table_layout::kFooterHeight
        - table_layout::kSectionGap * 2.0f;
    const float shellX = std::max(0.0f, (screen.width - shellWidth) * 0.5f);
    const float shellY = std::max(0.0f, (screen.height - shellHeight) * 0.5f);
    const float footerY = stageY + stageHeight + table_layout::kSectionGap;

    ui.stack("game.root")
        .size(screen.width, screen.height)
        .content([&] {
            ui.rect("game.background").size(screen.width, screen.height)
                .color({0.025f, 0.070f, 0.045f, 1.0f}).build();            ui.stack("game.shell")
                .position(shellX, shellY).size(shellWidth, shellHeight)
                .content([&] {
                    ui.row("game.header")
                        .position(table_layout::kShellPadding, table_layout::kShellPadding)
                        .size(innerWidth, table_layout::kHeaderHeight)
                        .alignItems(eui::Align::CENTER)
                        .content([&] {
                            ui.stack("game.header.left")
                                .size(innerWidth * 0.32f, table_layout::kHeaderHeight)
                                .content([&] {
                                    text(ui, "game.title", "Bot or Fold", innerWidth * 0.32f,
                                         42.0f, 36.0f);
                                    const std::string headerAction = state.onlineActive
                                        ? tr("Room", "房间") : tr("Table setup", "牌桌设置");
                                    components::button(ui, "game.header.setup")
                                        .position(0.0f, 44.0f)
                                        .size(180.0f, 44.0f)
                                        .text(headerAction)
                                        .fontSize(buttonFontFor(headerAction, 180.0f, 44.0f))
                                        .radius(6.0f)
                                        .theme(components::theme::dark(), false)
                                        .onClick(returnToSetup).build();
                                }).build();
                            const std::string status =
                                view.state == ControllerState::WaitingForHuman
                                ? tr("Your turn", "轮到你了")
                                : view.state == ControllerState::RoundFinished
                                ? tr("Result ready", "结果已出")
                                : state.onlineActive
                                ? tr("Waiting for other players...", "等待其他玩家……")
                                : (view.state == ControllerState::BotThinking
                                    ? tr("Bot is thinking...", "机器人思考中……") : tr("Round complete", "本手结束"));
                            text(ui, "game.street",
                                 holdem::cli::streetText(view.table.state, state.chinese)
                                     + "  -  " + status,
                                 innerWidth * 0.36f, 44.0f, 28.0f,
                                 (view.state == ControllerState::BotThinking
                                     && !state.onlineActive) ? kGold : kMuted,
                                 eui::HorizontalAlign::Center);
                            const holdem::client::RemoteView remoteView =
                                state.onlineActive ? remote.snapshot()
                                                   : holdem::client::RemoteView{};
                            const std::string modeText = state.onlineActive
                                ? (remoteView.roomCode.empty()
                                    ? tr("Online", "在线")
                                    : tr("Room ", "房间 ") + remoteView.roomCode)
                                : (view.config.mode == GameMode::Standard
                                    ? tr("Standard", "标准") : tr("Short Deck", "短牌"));
                            text(ui, "game.mode", modeText,
                                 innerWidth * 0.32f, 44.0f, 26.0f, kMuted,
                                 eui::HorizontalAlign::Right);
                        }).build();

                    composeTableStage(ui, view, table_layout::kShellPadding,
                                      stageY, innerWidth, stageHeight);

                    ui.stack("game.footer")
                        .position(table_layout::kShellPadding, footerY)
                        .size(innerWidth, table_layout::kFooterHeight)
                        .content([&] {
                            if (state.onlineActive
                                && view.state == ControllerState::WaitingForHuman) {
                                // 让倒计时在无输入/无动画时也以 10Hz 重绘。
                                ui.rect("game.action.timer.tick")
                                    .size(1.0f, 1.0f).opacity(0.0f)
                                    .zIndex(-50)
                                    .onTimer(0.1f, [] { app::requestUpdate(); })
                                    .build();
                            }
                            if (view.state == ControllerState::WaitingForHuman)
                                humanActions(ui, view, innerWidth);
                            else if (view.state == ControllerState::RoundFinished)
                                roundActions(ui, view, innerWidth);
                            else
                                text(ui, "game.bot.wait",
                                     state.onlineActive
                                         ? tr("Waiting for other players...", "等待其他玩家……")
                                         : tr("Calculating the next action...", "正在计算下一步行动……"),
                                     innerWidth, 48.0f, 16.0f, kMuted,
                                     eui::HorizontalAlign::Center);
                        }).build();
                }).build();
        }).build();

    scheduleBot(view);
}

void composeAndroidRaiseGesture(eui::Ui& ui, const eui::Screen& screen,
                                const ControllerView& view) {
#ifdef __ANDROID__
    const DecisionRequest& gestureDecision = view.table.decision;
    if (view.state != ControllerState::WaitingForHuman
        || !hasAction(gestureDecision, RAISE)
        || gestureDecision.maxRaise <= gestureDecision.minRaise) {
        return;
    }
    // 双指手势使用特殊 x 标记。接收层放在缩放画布之外并覆盖整个窗口，
    // 避免父级 scale 变换影响滚动目标的命中测试；普通点击仍由上层控件
    // 接收，因为该层位于 zIndex -100。
    ui.rect("game.android.raise.gesture")
        .size(screen.width, screen.height)
        .zIndex(-100).interactive()
        .onScroll([minimum = gestureDecision.minRaise,
                   maximum = gestureDecision.maxRaise](
                      const core::ScrollEvent& event) {
            constexpr double kAndroidTwoFingerMarker = 7777.0;
            const long long markerCount = std::llround(
                event.x / kAndroidTwoFingerMarker);
            if (markerCount < 1
                || std::fabs(event.x
                    - markerCount * kAndroidTwoFingerMarker) > 0.001
                || std::fabs(event.y) <= 0.001) return;
            requestFirstRaiseInteractionFullPaint();
            const int direction = event.y > 0.0 ? 1 : -1;
            const int notches = std::clamp(
                static_cast<int>(std::lround(std::fabs(event.y))),
                1, action_layout::kRaiseWheelMaxNotches);
            state.raiseAmount = raiseAmountFromWheel(
                state.raiseAmount, minimum, maximum, direction, notches);
        }).build();
#else
    (void)ui;
    (void)screen;
    (void)view;
#endif
}

void composeGame(eui::Ui& ui, const eui::Screen& screen, const ControllerView& view) {
    // 牌桌以 1080 高度为设计基准。手机的逻辑分辨率通常只有 1200x540
    // 左右；若直接按宽度比例排座位，玩家信息板的最小尺寸会压到公共牌
    // 区域。小屏时整体缩放设计画布，保持所有元素的比例和间距。
    constexpr float kDesignHeight = 1080.0f;
    if (screen.width <= screen.height) {
        composeGameCanvas(ui, screen, view);
        return;
    }
    composeAndroidRaiseGesture(ui, screen, view);
    // 以高度为基准缩放，并按窗口宽高比扩展设计画布，避免手机 20:9
    // 屏幕出现左右黑边，同时让页眉、页脚和牌桌一起等比缩小。
    const float availableHeight = std::max(
        1.0f, screen.height - kGameSafeTop - kGameSafeBottom);
    const float scale = availableHeight / kDesignHeight;
    const float designWidth = std::max(1.0f, screen.width / scale);
    if (std::fabs(scale - 1.0f) < 0.001f
        && std::fabs(designWidth - screen.width) < 0.5f
        && kGameSafeTop <= 0.0f) {
        composeGameCanvas(ui, screen, view);
        return;
    }
    const float scaledWidth = designWidth * scale;
    const float scaledHeight = kDesignHeight * scale;
    const float x = (screen.width - scaledWidth) * 0.5f;
    const float y = kGameSafeTop + (availableHeight - scaledHeight) * 0.5f;
    ui.rect("game.scaled.background")
        .size(screen.width, screen.height)
        .color({0.025f, 0.070f, 0.045f, 1.0f}).build();
    ui.stack("game.scaled")
        .position(x, y).size(designWidth, kDesignHeight)
        .scale(scale).transformOrigin(0.0f, 0.0f)
        .content([&] {
            composeGameCanvas(ui, eui::Screen{designWidth, kDesignHeight}, view);
        }).build();
}

void composeOnlineStatusOverlay(eui::Ui& ui, const eui::Screen& screen) {
    if (!state.onlineActive) return;
    const holdem::client::RemoteView view = remote.snapshot();
    std::string message;
    if (view.phase == holdem::client::SessionPhase::Disconnected) {
        message = view.sessionToken.empty()
            ? tr("Disconnected from the server.", "与服务器断开连接。")
            : tr("Connection lost. Reconnecting...", "连接中断，正在重连……");
    } else if (view.phase == holdem::client::SessionPhase::Reconnecting) {
        message = tr("Reconnecting...", "正在重连……");
    }
    if (message.empty()) return;

    const float width = std::min(screen.width - 32.0f, 460.0f);
    const float x = (screen.width - width) * 0.5f;
    ui.stack("online.status.overlay")
        .position(x, kOnlineStatusTop).size(width, 48.0f).zIndex(600)
        .content([&] {
            ui.rect("online.status.bg").size(width, 48.0f)
                .color({0.30f, 0.075f, 0.085f, 0.94f}).radius(8.0f)
                .border(1.0f, kRedHover).build();
            textAt(ui, "online.status.text", message, 0.0f, 0.0f,
                   width, 48.0f, 17.0f, kText,
                   eui::HorizontalAlign::Center);
        }).build();
}

void composeError(eui::Ui& ui, const eui::Screen& screen, const ControllerView& view) {
    if (view.state != ControllerState::Error) return;
    const float panelX = std::max(0.0f, (screen.width - 460.0f) * 0.5f);
    const float panelY = std::max(0.0f, (screen.height - 216.0f) * 0.5f);
    ui.stack("error.overlay")
        .size(screen.width, screen.height)
        .zIndex(1000)
        .content([&] {
            ui.rect("error.scrim").size(screen.width, screen.height)
                .color({0.0f, 0.0f, 0.0f, 0.68f}).interactive().build();
            ui.stack("error.panel")
                .position(panelX, panelY).size(460.0f, 216.0f)
                .content([&] {
                    ui.rect("error.panel.background")
                        .size(460.0f, 216.0f).color(kSurface).radius(8.0f)
                        .border(1.0f, kRed).build();
                    ui.column("error.content")
                        .size(460.0f, 216.0f).padding(20.0f).gap(12.0f)
                        .content([&] {
                            text(ui, "error.title", tr("Action failed", "操作失败"), 420.0f, 30.0f, 22.0f, kRedHover);
                            ui.text("error.message").size(420.0f, 66.0f)
                                .text(view.errorMessage).fontSize(16.0f).lineHeight(22.0f)
                                .wrap(true).color(kText).build();
                            components::button(ui, "error.dismiss")
                                .size(160.0f, 44.0f).text(tr("Dismiss", "关闭")).fontSize(16.0f)
                                .radius(6.0f)
                                .colors(kRed, kRedHover, kRedPressed)
                                .onClick([] {
                                    activeFrontend().dismissError();
                                    app::detail::requestFullPaint();
                                    app::requestUpdate();
                                }).build();
                        }).build();
                }).build();
        }).build();
}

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
