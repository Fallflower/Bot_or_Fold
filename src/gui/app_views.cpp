#include "gui/app_internal.h"
#include "core/dsl_runtime.h"
#include "components/components.h"
#include "core/render/text.h"
#include "cliText.h"
#include "guiPresentation.h"
#include "position.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <string>

namespace app {
void text(eui::Ui& ui, const std::string& id, const std::string& value,
          float width, float height, float fontSize,
          const eui::Color& color,
          eui::HorizontalAlign align) {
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


void textAt(eui::Ui& ui, const std::string& id, const std::string& value,
            float x, float y, float width, float height, float fontSize,
            const eui::Color& color,
            eui::HorizontalAlign align) {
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

    std::string label = holdem::cli::actionText(player.lastAction.act, gApp.state.chinese);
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
    return {holdem::cli::handTypeText(*player.handType, gApp.state.chinese), {}};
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
    const bool changed = gApp.state.decisionPlayer != decision.playerIndex
        || gApp.state.decisionStreet != view.table.stateCode
        || gApp.state.decisionToCall != decision.chipsToCall;
    if (!changed) return;

    gApp.state.decisionPlayer = decision.playerIndex;
    gApp.state.decisionStreet = view.table.stateCode;
    gApp.state.decisionToCall = decision.chipsToCall;
    gApp.state.raiseAmount = decision.minRaise > 0 ? decision.minRaise : 0;
    gApp.state.raiseInteractionNeedsFullPaint = true;
}

void requestFullPaintForViewTransition(const ControllerView& view) {
    const int activePlayer = view.hasGame ? view.table.activePlayerIndex : -1;
    const int street = view.hasGame ? view.table.stateCode : -1;
    const bool changed = !gApp.state.paintSignatureInitialized
        || gApp.state.paintedHasGame != view.hasGame
        || gApp.state.paintedControllerState != view.state
        || gApp.state.paintedActivePlayer != activePlayer
        || gApp.state.paintedStreet != street;
    if (!changed) return;

    gApp.state.paintSignatureInitialized = true;
    gApp.state.paintedHasGame = view.hasGame;
    gApp.state.paintedControllerState = view.state;
    gApp.state.paintedActivePlayer = activePlayer;
    gApp.state.paintedStreet = street;
    app::detail::requestFullPaint();
}

void requestFirstRaiseInteractionFullPaint() {
    if (!gApp.state.raiseInteractionNeedsFullPaint) return;
    gApp.state.raiseInteractionNeedsFullPaint = false;
    app::detail::requestFullPaint();
}

void updateAnimationSnapshot(const ControllerView& view) {
    if (!view.hasGame) {
        gApp.state.animationSnapshotInitialized = false;
        gApp.state.animationCommitted.clear();
        gApp.state.chipFlightAmounts.clear();
        return;
    }

    const size_t playerCount = view.table.players.size();
    const bool newRound = gApp.state.animationSnapshotInitialized
        && gApp.state.animationObservedSettledRound && !view.table.roundSettled;
    const bool reset = !gApp.state.animationSnapshotInitialized
        || gApp.state.animationCommitted.size() != playerCount || newRound;

    if (reset) {
        gApp.state.animationCommitted.resize(playerCount);
        gApp.state.chipFlightAmounts.assign(playerCount, 0);
        for (size_t i = 0; i < playerCount; ++i)
            gApp.state.animationCommitted[i] = view.table.players[i].committed;
        gApp.state.animationSnapshotInitialized = true;
    } else {
        if (gApp.state.chipFlightAmounts.size() != playerCount)
            gApp.state.chipFlightAmounts.assign(playerCount, 0);
        for (size_t i = 0; i < playerCount; ++i) {
            const int committed = view.table.players[i].committed;
            if (committed > gApp.state.animationCommitted[i])
                gApp.state.chipFlightAmounts[i] = committed - gApp.state.animationCommitted[i];
            gApp.state.animationCommitted[i] = committed;
        }
    }
    gApp.state.animationObservedSettledRound = view.table.roundSettled;
}

void scheduleBot(const ControllerView& view) {
    if (gApp.state.onlineActive) return;
    if (view.state != ControllerState::BotThinking || gApp.state.botTaskPending) return;

    gApp.state.botTaskPending = true;
    const bool accepted = app::async::restart(
        "holdem.bot.advance",
        [] { return gApp.controller.advanceBot(); },
        [](const app::async::Result<bool>&) { gApp.state.botTaskPending = false; });
    if (!accepted) gApp.state.botTaskPending = false;
}

void settleEndedRoundIfNeeded(const ControllerView& view) {
    // 在线模式的结算完全由服务端完成，客户端不再调用 settleRound()。
    if (gApp.state.onlineActive) return;
    if (!view.hasGame || view.state == ControllerState::Error
        || !view.table.roundEnded || view.table.roundSettled
        || gApp.state.autoSettlementPending) {
        return;
    }

    gApp.state.autoSettlementPending = true;
    const bool settled = gApp.controller.settleRound();
    gApp.state.autoSettlementPending = false;
    if (settled) {
        // settleRound() publishes a new view; schedule the next frame so the
        // table immediately shows all cards and the winner highlight.
        app::detail::requestFullPaint();
        app::requestUpdate();
    }
}

std::string onlineStatusText(const holdem::client::RemoteView& view) {
    if (gApp.state.onlineConnecting) {
        return tr("Connecting to ", "正在连接 ") + gApp.state.serverAddress + "……";
    }
    if (!gApp.state.onlineError.empty()) return gApp.state.onlineError;
    switch (view.phase) {
    case holdem::client::SessionPhase::Disconnected:
        return view.sessionToken.empty()
            ? tr("Disconnected.", "连接已断开。")
            : tr("Connection lost. Reconnecting...", "连接中断，正在重连……");
    case holdem::client::SessionPhase::Connecting:
        return tr("Connected. Waiting for the server handshake...", "已连接，等待服务器握手……");
    case holdem::client::SessionPhase::Lobby:
        if (gApp.state.onlineIntent == 1) return tr("Creating room...", "正在创建房间……");
        if (gApp.state.onlineIntent == 2) return tr("Joining room...", "正在加入房间……");
        return tr("Connected.", "已连接。");
    case holdem::client::SessionPhase::InRoom:
        return tr("In room.", "房间中。");
    case holdem::client::SessionPhase::InHand:
        return tr("Hand in progress.", "牌局进行中。");
    case holdem::client::SessionPhase::Reconnecting:
        return tr("Reconnecting...", "正在重连……");
    }
    return tr("Unknown gApp.state.", "未知状态。");
}

void composeOnlineWaiting(eui::Ui& ui, const eui::Screen& screen,
                          const holdem::client::RemoteView& view) {
    const float panelWidth = std::min(560.0f, std::max(320.0f, screen.width - 48.0f));
    const bool hosting = gApp.state.localHostActive;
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
                   gApp.state.onlineError.empty() ? kMuted : kRedHover,
                   eui::HorizontalAlign::Center);
            textAt(ui, "online.waiting.server",
                   hosting ? tr("Local server", "本机服务器") : gApp.state.serverAddress,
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
            if (gApp.state.localHostActive) {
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
                    activate = [seatIndex] { gApp.remote.sit(seatIndex); };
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
                                          [] { gApp.remote.stand(); });
                                if (own->sittingOut) {
                                    addAction("online.action.rebuy", tr("Re-buy", "重买"), 134.0f,
                                              kGold, kGoldHover, kGoldPressed,
                                              [] { gApp.remote.rebuy(); });
                                } else if (!ready) {
                                    addAction("online.action.ready", tr("Ready", "准备"), 134.0f,
                                              kGreen, kGreenHover, kGreenPressed,
                                              [] { gApp.remote.setReady(true); });
                                } else {
                                    addAction("online.action.unready", tr("Unready", "取消准备"),
                                              146.0f, kGold, kGoldHover, kGoldPressed,
                                              [] { gApp.remote.setReady(false); });
                                }
                            }
                            const bool canStartHand = roomCanStart(room);
                            if (isRoomOwner(view)
                                && room.phase == holdem::protocol::RoomPhase::Waiting) {
                                addAction("online.action.start", tr("Start game", "开始游戏"),
                                          172.0f, kGreen, kGreenHover, kGreenPressed,
                                          [] { gApp.remote.startGame(); }, canStartHand);
                            }
                            if (isRoomOwner(view)
                                && room.phase == holdem::protocol::RoomPhase::Settled) {
                                addAction("online.action.next", tr("Next hand", "下一手"),
                                          158.0f, kGreen, kGreenHover, kGreenPressed,
                                          [] { gApp.remote.nextHand(); }, canStartHand);
                            }
                            if (view.table.has_value()) {
                                addAction("online.action.table", tr("View table", "查看牌桌"),
                                          158.0f, kGold, kGoldHover, kGoldPressed,
                                          [] {
                                              gApp.state.onlineShowTable = true;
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
                tr("Pos  ", "位置 ") + holdem::cli::positionText(player.position, gApp.state.chinese);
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
        && player.index < static_cast<int>(gApp.state.chipFlightAmounts.size())
        && gApp.state.chipFlightAmounts[static_cast<size_t>(player.index)] > 0;
    const int amount = flying
        ? gApp.state.chipFlightAmounts[static_cast<size_t>(player.index)] : 0;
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
                    || playerIndex >= static_cast<int>(gApp.state.chipFlightAmounts.size())
                    || gApp.state.chipFlightAmounts[static_cast<size_t>(playerIndex)] != amount) {
                    return;
                }
                gApp.state.chipFlightAmounts[static_cast<size_t>(playerIndex)] = 0;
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
                if (gApp.state.onlineActive && player.human
                    && view.state == ControllerState::WaitingForHuman) {
                    actionTimeFraction = gApp.remote.actionTimeFraction();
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
    gApp.state.raiseAmount = std::clamp(gApp.state.raiseAmount, minimum, maximum);

    const float value = raiseSliderValue(gApp.state.raiseAmount, minimum, maximum);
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
                .text(std::to_string(gApp.state.raiseAmount)).fontSize(18.0f).lineHeight(22.0f)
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
                        gApp.state.raiseDragStartValue = position;
                        gApp.state.raiseDragWidth = bounds.width;
                        requestFirstRaiseInteractionFullPaint();
                        gApp.state.raiseAmount = raiseAmountFromSlider(
                            position, minimum, maximum);
                    })
                    .onDrag([minimum, maximum](const core::dsl::DragEvent& event) {
                        if (gApp.state.raiseDragWidth <= 0.0f) return;
                        const float position = std::clamp(
                            gApp.state.raiseDragStartValue
                                + static_cast<float>(event.totalX)
                                    / gApp.state.raiseDragWidth,
                            0.0f, 1.0f);
                        requestFirstRaiseInteractionFullPaint();
                        gApp.state.raiseAmount = raiseAmountFromSlider(
                            position, minimum, maximum);
                    })
                    .onScroll([minimum, maximum](const core::ScrollEvent& event) {
                        if (std::fabs(event.y) <= 0.001) return;
                        requestFirstRaiseInteractionFullPaint();
                        const int notches = std::clamp(
                            static_cast<int>(std::lround(std::fabs(event.y))),
                            1, action_layout::kRaiseWheelMaxNotches);
                        const int direction = event.y > 0.0 ? 1 : -1;
                        gApp.state.raiseAmount = raiseAmountFromWheel(
                            gApp.state.raiseAmount, minimum, maximum, direction, notches);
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
            const std::string raiseLabel = gApp.state.raiseAmount == decision.maxRaise
                ? tr("All-in", "全下")
                : tr("Raise ", "加注 ") + std::to_string(gApp.state.raiseAmount);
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
                .onClick([] { activeFrontend().submitHumanAction({RAISE, gApp.state.raiseAmount}); }).build();
        }).build();
}

void returnToSetup() {
    if (gApp.state.onlineActive) {
        gApp.state.onlineShowTable = false;
        // 牌桌与房间使用两套完全不同的全屏布局；只请求增量更新会留下
        // 上一帧的牌桌/座位残影，Android 上尤其明显。
        app::detail::requestFullPaint();
        app::requestUpdate();
        return;
    }
    gApp.controller.returnToSetup();
    gApp.state.botTaskPending = false;
    holdem::gui::requestPresentation(
        holdem::gui::Presentation::Setup,
        kSetupWidth,
        kSetupHeight);
}

void nextRound() {
    if (activeFrontend().nextRound()) {
        gApp.state.decisionPlayer = -1;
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
    if (gApp.state.onlineActive) {
        const holdem::client::RemoteView remoteView = gApp.remote.snapshot();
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
                        .onClick([] { gApp.remote.nextHand(); }).build();
                }
                components::button(ui, "game.round.room")
                    .position(roomX, 0.0f)
                    .size(160.0f, 52.0f).text(roomLabel)
                    .fontSize(buttonFontFor(roomLabel, 160.0f, 52.0f)).radius(6.0f)
                    .theme(components::theme::dark(), false)
                    .onClick([] {
                        gApp.state.onlineShowTable = false;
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
                                    const std::string headerAction = gApp.state.onlineActive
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
                                : gApp.state.onlineActive
                                ? tr("Waiting for other players...", "等待其他玩家……")
                                : (view.state == ControllerState::BotThinking
                                    ? tr("Bot is thinking...", "机器人思考中……") : tr("Round complete", "本手结束"));
                            text(ui, "game.street",
                                 holdem::cli::streetText(view.table.state, gApp.state.chinese)
                                     + "  -  " + status,
                                 innerWidth * 0.36f, 44.0f, 28.0f,
                                 (view.state == ControllerState::BotThinking
                                     && !gApp.state.onlineActive) ? kGold : kMuted,
                                 eui::HorizontalAlign::Center);
                            const holdem::client::RemoteView remoteView =
                                gApp.state.onlineActive ? gApp.remote.snapshot()
                                                   : holdem::client::RemoteView{};
                            const std::string modeText = gApp.state.onlineActive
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
                            if (gApp.state.onlineActive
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
                                     gApp.state.onlineActive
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
            gApp.state.raiseAmount = raiseAmountFromWheel(
                gApp.state.raiseAmount, minimum, maximum, direction, notches);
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
    if (!gApp.state.onlineActive) return;
    const holdem::client::RemoteView view = gApp.remote.snapshot();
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


}
