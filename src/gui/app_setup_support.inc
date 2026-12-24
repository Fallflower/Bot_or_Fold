// Included by app.cpp to keep the shared UI state in one translation unit.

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
