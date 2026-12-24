#include "gui/app_internal.h"
#include "gui/app_settings.h"
#include "cliText.h"
#include "guiPresentation.h"
#include "position.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace app {
void loadLanguage() {
    gApp.state.chinese = settings::loadChineseLanguage(gApp.state.chinese);
}

void saveLanguage() {
    settings::saveChineseLanguage(gApp.state.chinese);
}

std::string tr(const std::string& english, const std::string& chinese) {
    return gApp.state.chinese ? chinese : english;
}

IGameFrontend& activeFrontend() {
    return gApp.state.onlineActive
        ? static_cast<IGameFrontend&>(gApp.remote)
        : static_cast<IGameFrontend&>(gApp.controller);
}

bool localHostRunning() {
    return gApp.state.localHostActive && gApp.state.localHost
        && gApp.state.localHost->running();
}

void refreshLocalHostAddresses() {
    if (!gApp.state.localHostActive || !gApp.state.localHost) return;
    const auto now = std::chrono::steady_clock::now();
    if (now < gApp.state.localHostAddressRefreshAt) return;
    gApp.state.localHostAddressRefreshAt = now + std::chrono::seconds(1);
    gApp.state.localHostAddresses = gApp.state.localHost->addresses();
}

std::string localHostAddressText() {
    if (!gApp.state.localHostActive || !gApp.state.localHost) return {};
    const std::uint16_t port = gApp.state.localHost->port();
    const std::string suffix = ":" + std::to_string(port != 0 ? port : 7777);

    std::string result;
    const std::size_t count = std::min<std::size_t>(
        gApp.state.localHostAddresses.size(), 2);
    for (std::size_t i = 0; i < count; ++i) {
        if (!result.empty()) result += ", ";
        result += gApp.state.localHostAddresses[i] + suffix;
    }
    if (count == 0) result = "127.0.0.1" + suffix;
    if (gApp.state.localHostAddresses.size() > count) result += ", ...";
    return result;
}

void stopLocalHost() {
    if (gApp.state.localHost) gApp.state.localHost->stop();
    gApp.state.localHostActive = false;
    gApp.state.localHostAddresses.clear();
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

void saveSavedSession() {
    settings::saveSession({gApp.state.serverAddress, gApp.state.playerName,
                           gApp.state.savedToken});
}

void clearSavedSession() {
    gApp.state.savedToken.clear();
    settings::clearSavedSession();
}

void applyDemoEnvironment() {
    static bool applied = false;
    if (applied) return;
    applied = true;
    const settings::DemoOverrides overrides = settings::readDemoOverrides();
    if (overrides.onlineSelected) gApp.state.onlineSelected = true;
    if (overrides.serverAddressProvided) {
        gApp.state.serverAddress = overrides.serverAddress;
        gApp.state.serverLocal = false;
    }
    if (overrides.playerNameProvided) gApp.state.playerName = overrides.playerName;
    if (overrides.joinCodeProvided) {
        gApp.state.onlineSelected = true;
        gApp.state.serverLocal = false;
        gApp.state.onlineCreate = 1;
        gApp.state.joinCode = overrides.joinCode;
    }
    if (overrides.localServerProvided) {
        gApp.state.serverLocal = overrides.localServer;
    }
    if (overrides.autoRoomProvided) {
        gApp.state.onlineSelected = true;
        gApp.state.onlineCreate = overrides.createRoom ? 0 : 1;
        gApp.state.playerCount = 9;
        gApp.state.onlineBots = 0;
    }
}

void loadSavedSession() {
    if (gApp.state.savedSessionLoaded) return;
    gApp.state.savedSessionLoaded = true;
    const auto session = settings::loadSavedSession();
    if (!session.has_value()) return;
    gApp.state.savedToken = session->token;
    if (!session->serverAddress.empty())
        gApp.state.serverAddress = session->serverAddress;
    if (!session->playerName.empty())
        gApp.state.playerName = session->playerName;
    gApp.state.onlineSelected = true;
    // Saved tokens belong to remote servers, never the local host.
    gApp.state.serverLocal = false;
}

void persistSessionIfNeeded(const holdem::client::RemoteView& view) {
    // 本机宿主的回环会话只在 server 存活期间有效，进程重启后无法恢复。
    if (gApp.state.localHostActive) return;
    if (view.sessionToken.empty()) return;
    if (view.sessionToken == gApp.state.savedToken) return;
    gApp.state.savedToken = view.sessionToken;
    saveSavedSession();
}

void pollRemoteLoop();

void startOnlinePolling() {
    if (gApp.state.onlinePollRunning || !gApp.state.onlineActive) return;
    gApp.state.onlinePollRunning = true;
    pollRemoteLoop();
}

void pollRemoteLoop() {
    if (!gApp.state.onlineActive) {
        gApp.state.onlinePollRunning = false;
        return;
    }
    const bool accepted = app::async::restart(
        "holdem.online.poll",
        [] { gApp.remote.waitForChange(std::chrono::milliseconds(100)); },
        [](const app::async::Result<void>&) {
            if (!gApp.state.onlineActive) {
                gApp.state.onlinePollRunning = false;
                return;
            }
            app::requestUpdate();
            pollRemoteLoop();
        });
    if (!accepted) gApp.state.onlinePollRunning = false;
}

void leaveOnline(bool clearSession) {
    const bool wasLocalHost = gApp.state.localHostActive;
    gApp.state.onlineActive = false;
    gApp.state.onlineConnecting = false;
    gApp.state.onlineReconnectInFlight = false;
    gApp.state.onlineShowTable = false;
    gApp.state.onlineShownHandId = 0;
    gApp.state.onlineIntent = 0;
    gApp.state.onlineIntentSent = false;
    gApp.state.onlinePollRunning = false;
    gApp.state.onlineError.clear();
    app::async::cancel("holdem.online.connect");
    app::async::cancel("holdem.online.reconnect");
    app::async::cancel("holdem.online.poll");
    gApp.remote.close();
    if (wasLocalHost) {
        stopLocalHost();
        // 宿主会话结束后回环地址不再有效，避免下次启动显示“恢复会话”。
        clearSession = true;
        gApp.state.serverAddress = "127.0.0.1:7777";
    }
    if (clearSession) clearSavedSession();
    holdem::gui::requestPresentation(
        holdem::gui::Presentation::Setup, kSetupWidth, kSetupHeight);
    app::requestUpdate();
}

void scheduleOnlineReconnect() {
    if (!gApp.state.onlineActive || gApp.state.onlineConnecting
        || gApp.state.onlineReconnectInFlight) {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now < gApp.state.nextReconnectAt) return;
    const holdem::client::RemoteView view = gApp.remote.snapshot();
    if (view.sessionToken.empty()) return;

    std::string host;
    std::uint16_t port = 0;
    if (!parseServerAddress(trimmed(gApp.state.serverAddress), host, port)) return;

    gApp.state.onlineReconnectInFlight = true;
    gApp.state.nextReconnectAt = now + std::chrono::seconds(2);
    const std::string token = view.sessionToken;
    const bool accepted = app::async::restart(
        "holdem.online.reconnect",
        [host, port, token]() -> app::async::Result<void> {
            std::string error;
            if (!gApp.remote.connect(host, port, &error)) {
                return app::async::failure<void>(
                    error.empty() ? tr("reconnect failed", "重连失败") : error);
            }
            if (!gApp.remote.sendResume(token)) {
                return app::async::failure<void>(tr("failed to send resume", "发送恢复会话请求失败"));
            }
            return app::async::success();
        },
        [](const app::async::Result<void>& result) {
            if (!gApp.state.onlineActive) return;
            gApp.state.onlineReconnectInFlight = false;
            if (!result.ok) {
                gApp.state.onlineError = result.error;
                gApp.state.nextReconnectAt =
                    std::chrono::steady_clock::now() + std::chrono::seconds(2);
            }
            app::requestUpdate();
        });
    if (!accepted) gApp.state.onlineReconnectInFlight = false;
}

void ensureOnlineProgress() {
    if (!gApp.state.onlineActive) return;
    const holdem::client::RemoteView view = gApp.remote.snapshot();
    persistSessionIfNeeded(view);
    gApp.demoReadyFile.notify(view);
    // 只有确认已经进入房间后才消费 create/join 意图。连接中可能仍缓存
    // 上一个会话的房间，不能据此取消本次建房/加入请求。
    if (view.phase == holdem::client::SessionPhase::InRoom
        || view.phase == holdem::client::SessionPhase::InHand) {
        gApp.state.onlineIntent = 0;
        gApp.state.onlineIntentSent = false;
    }

    if (view.phase == holdem::client::SessionPhase::Disconnected) {
        if (!view.sessionToken.empty()) {
            scheduleOnlineReconnect();
        }
        return;
    }

    if (!view.room.has_value() && view.lastError.has_value()) {
        gApp.state.onlineError = view.lastError->message;
        gApp.state.onlineIntent = 0;
        gApp.state.onlineIntentSent = false;
        if (view.lastError->code == holdem::protocol::ErrorCode::Unauthorized) {
            clearSavedSession();
        }
    }

    if (gApp.state.onlineIntent != 0 && !gApp.state.onlineIntentSent
        && view.phase == holdem::client::SessionPhase::Lobby) {
        gApp.state.onlineIntentSent = true;
        bool sent = false;
        if (gApp.state.onlineIntent == 1) {
            holdem::protocol::RoomConfig config;
            config.mode = gApp.state.mode == 0 ? GameMode::Standard : GameMode::ShortDeck;
            config.maxSeats = gApp.state.playerCount;
            config.startingChips = gApp.state.initialChips;
            config.fillWithBots = gApp.state.onlineBots == 1;
            sent = gApp.remote.createRoom(config);
        } else {
            const std::string code = trimmed(gApp.state.joinCode);
            sent = !code.empty() && gApp.remote.joinRoom(code);
        }
        if (!sent) {
            gApp.state.onlineError = gApp.state.onlineIntent == 1
                ? tr("Failed to send create_room.", "发送建房请求失败。")
                : tr("Please enter a room code.", "请输入房间码。");
            gApp.state.onlineIntent = 0;
            gApp.state.onlineIntentSent = false;
        }
    }
}

bool startLocalHostForOnline();

void beginOnline() {
    if (gApp.state.onlineConnecting) return;
    gApp.state.onlineError.clear();
    // 本地加入复用已有服务器，不能另起服务器或覆盖加入意图。
    gApp.state.onlineIntent = gApp.state.onlineCreate == 0 ? 1 : 2;
    gApp.state.onlineIntentSent = false;
    gApp.state.onlineShowTable = false;
    gApp.state.onlineShownHandId = 0;

    if (gApp.state.onlineActive) {
        ensureOnlineProgress();
        app::requestUpdate();
        return;
    }

    if (holdem::gui::startsLocalServer(gApp.state.serverLocal, gApp.state.onlineCreate == 0)
        && !startLocalHostForOnline()) return;

    std::string host;
    std::uint16_t port = 0;
    if (!parseServerAddress(trimmed(gApp.state.serverAddress), host, port)) {
        gApp.state.onlineError = tr("Server must be HOST or HOST:PORT.", "服务器地址格式应为 主机 或 主机:端口。");
        if (gApp.state.serverLocal) stopLocalHost();
        return;
    }

    gApp.state.onlineActive = true;
    gApp.state.onlineConnecting = true;
    // 在线房间/牌桌使用固定横屏布局。提前在等待页完成方向切换，
    // 避免进入房间后才旋转，EUI 的 retained layer 会在旋转时留下
    // 旧座位卡片，造成桌面缩到左上角或玩家框重复/缺失。
    holdem::gui::requestPresentation(
        holdem::gui::Presentation::Game, kTableWidth, kTableHeight);
    gApp.state.nextReconnectAt = std::chrono::steady_clock::now();
    startOnlinePolling();
    const std::string name =
        gApp.state.playerName.empty() ? std::string(tr("Player", "玩家")) : gApp.state.playerName;
    const bool accepted = app::async::restart(
        "holdem.online.connect",
        [host, port, name]() -> app::async::Result<void> {
            std::string error;
            if (!gApp.remote.connect(host, port, &error)) {
                return app::async::failure<void>(
                    error.empty() ? tr("connect failed", "连接失败") : error);
            }
            if (!gApp.remote.sendHello(name)) {
                return app::async::failure<void>(tr("failed to send hello", "发送握手请求失败"));
            }
            return app::async::success();
        },
        [](const app::async::Result<void>& result) {
            if (!gApp.state.onlineActive) return;
            gApp.state.onlineConnecting = false;
            if (!result.ok) {
                gApp.state.onlineError = result.error;
                gApp.state.onlineIntent = 0;
                gApp.state.onlineIntentSent = false;
                gApp.remote.close();
                if (gApp.state.localHostActive) stopLocalHost();
            }
            app::requestUpdate();
        });
    if (!accepted) {
        gApp.state.onlineConnecting = false;
        gApp.state.onlineError = tr("Failed to start the connection task.", "连接任务启动失败。");
        if (gApp.state.localHostActive) stopLocalHost();
    }
    app::requestUpdate();
}

bool startLocalHostForOnline() {
    if (!gApp.state.localHost) {
        gApp.state.localHost = std::make_unique<holdem::gui::LocalHost>();
    }

    if (!gApp.state.localHost->running()) {
        std::string error;
        if (!gApp.state.localHost->start(7777, &error)) {
            gApp.state.onlineError = tr("Failed to start local host: ", "本地服务器启动失败：") + error;
            gApp.state.localHostActive = false;
            return false;
        }
    }

    gApp.state.localHostActive = true;
    gApp.state.localHostAddresses = gApp.state.localHost->addresses();
    gApp.state.localHostAddressRefreshAt =
        std::chrono::steady_clock::now() + std::chrono::seconds(1);
    gApp.state.serverAddress = "127.0.0.1:"
        + std::to_string(gApp.state.localHost->port());
    gApp.state.onlineSelected = true;
    gApp.state.onlineCreate = 0;
    clearSavedSession();
    return true;
}

void beginOnlineResume() {
    if (gApp.state.onlineConnecting || gApp.state.savedToken.empty()
        || gApp.state.serverLocal) {
        return;
    }
    std::string host;
    std::uint16_t port = 0;
    if (!parseServerAddress(trimmed(gApp.state.serverAddress), host, port)) {
        gApp.state.onlineError = tr("Server must be HOST or HOST:PORT.", "服务器地址格式应为 主机 或 主机:端口。");
        return;
    }

    gApp.state.onlineError.clear();
    gApp.state.onlineIntent = 0;
    gApp.state.onlineIntentSent = false;
    gApp.state.onlineShowTable = false;
    gApp.state.onlineShownHandId = 0;
    gApp.state.onlineActive = true;
    gApp.state.onlineConnecting = true;
    holdem::gui::requestPresentation(
        holdem::gui::Presentation::Game, kTableWidth, kTableHeight);
    gApp.state.nextReconnectAt = std::chrono::steady_clock::now();
    startOnlinePolling();
    const std::string token = gApp.state.savedToken;
    const bool accepted = app::async::restart(
        "holdem.online.connect",
        [host, port, token]() -> app::async::Result<void> {
            std::string error;
            if (!gApp.remote.connect(host, port, &error)) {
                return app::async::failure<void>(
                    error.empty() ? tr("connect failed", "连接失败") : error);
            }
            if (!gApp.remote.sendResume(token)) {
                return app::async::failure<void>(tr("failed to send resume", "发送恢复会话请求失败"));
            }
            return app::async::success();
        },
        [](const app::async::Result<void>& result) {
            if (!gApp.state.onlineActive) return;
            gApp.state.onlineConnecting = false;
            if (!result.ok) {
                gApp.state.onlineError = result.error;
                gApp.remote.close();
            }
            app::requestUpdate();
        });
    if (!accepted) {
        gApp.state.onlineConnecting = false;
        gApp.state.onlineError = tr("Failed to start the connection task.", "连接任务启动失败。");
    }
    app::requestUpdate();
}

}
