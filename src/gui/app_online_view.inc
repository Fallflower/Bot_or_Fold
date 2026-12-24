// Included by app.cpp to keep the shared UI state in one translation unit.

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
