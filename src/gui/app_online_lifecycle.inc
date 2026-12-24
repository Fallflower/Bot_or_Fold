// Included by app.cpp to keep the shared UI state in one translation unit.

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
