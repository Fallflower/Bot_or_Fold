// Included by app.cpp to keep the shared UI state in one translation unit.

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
