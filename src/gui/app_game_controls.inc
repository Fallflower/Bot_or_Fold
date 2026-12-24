// Included by app.cpp to keep the shared UI state in one translation unit.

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
