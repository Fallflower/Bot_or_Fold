#include "gui/app_internal.h"
#include "components/components.h"
#include "core/dsl_runtime.h"
#include "cliText.h"
#include "guiPresentation.h"
#include "position.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <string>

namespace app {
std::string selectedPositionName() {
    const Position positions(gApp.state.playerCount, gApp.state.playerCount - 1);
    return holdem::cli::positionText(positions[gApp.state.humanPlayerIndex], gApp.state.chinese);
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
                    gApp.state.humanPlayerIndex = (gApp.state.humanPlayerIndex + gApp.state.playerCount - 1)
                        % gApp.state.playerCount;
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
                    gApp.state.humanPlayerIndex = (gApp.state.humanPlayerIndex + 1) % gApp.state.playerCount;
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
    return gApp.state.onlineSelected && !gApp.state.serverLocal
        && !gApp.state.savedToken.empty();
}

int setupRowCount() {
    // Language 行在离线和在线模式下都存在。
    if (!gApp.state.onlineSelected) return 7;
    // 在线固定五行：Play mode、Player name、Server、Address、Room action。
    int count = 6;
    if (gApp.state.onlineCreate == 0) {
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
    config.playerName = gApp.state.playerName;
    config.playerCount = gApp.state.playerCount;
    config.initialChips = gApp.state.initialChips;
    config.humanPlayerIndex = gApp.state.humanPlayerIndex;
    config.mode = gApp.state.mode == 0 ? GameMode::Standard : GameMode::ShortDeck;
    if (gApp.controller.startGame(config)) {
        gApp.state.decisionPlayer = -1;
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
        if (gApp.state.onlineSelected) {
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
                     gApp.state.onlineSelected ? tr("Play online with other people", "和附近玩家在线对战")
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
                            .selected(gApp.state.chinese ? 1 : 0)
                            .onChange([](int value) {
                                gApp.state.chinese = value == 1;
                                saveLanguage();
                                gApp.state.setupScrollOffset = 0.0f;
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
                            .selected(gApp.state.onlineSelected ? 1 : 0)
                            .onChange([](int value) {
                                gApp.state.onlineSelected = value == 1;
                                gApp.state.onlineError.clear();
                                gApp.state.setupScrollOffset = 0.0f;
                            }).build();
                    });
                });
                rows.push_back([&](eui::Ui& rowUi, float width) {
                    setupRow(rowUi, metrics, "setup.name", tr("Player name", "玩家名称"), width,
                             [&](float controlWidth) {
                        components::input(rowUi, "setup.name.input")
                            .size(controlWidth, metrics.controlHeight)
                            .fontSize(metrics.controlFont)
                            .value(gApp.state.playerName).placeholder(tr("Player", "玩家"))
                            .onChange([](const std::string& value) {
                                gApp.state.playerName = value;
                            }).build();
                    });
                });

                if (gApp.state.onlineSelected) {
                    rows.push_back([&](eui::Ui& rowUi, float width) {
                        setupRow(rowUi, metrics, "setup.net.location", tr("Server", "服务器"), width,
                                 [&](float controlWidth) {
                            components::segmented(rowUi, "setup.net.location.segmented")
                                .size(controlWidth, metrics.controlHeight)
                                .fontSize(metrics.controlFont)
                                .items({tr("Local", "本地"), tr("Remote", "远程")})
                                .selected(gApp.state.serverLocal ? 0 : 1)
                                .onChange([](int value) {
                                    gApp.state.serverLocal = value == 0;
                                    if (gApp.state.serverLocal) gApp.state.serverAddress = "127.0.0.1:7777";
                                    gApp.state.onlineError.clear();
                                    gApp.state.setupScrollOffset = 0.0f;
                                }).build();
                        });
                    });

                    // Address 与 Room action 始终占据固定行高。Local 模式
                    // 显示本机提示而不是移除该行，避免切换 Server 时整页
                    // 重新排版、输入框跳动以及面板高度突然增加。
                    rows.push_back([&](eui::Ui& rowUi, float width) {
                        setupRow(rowUi, metrics, "setup.net.server", tr("Address", "地址"), width,
                                 [&](float controlWidth) {
                            if (gApp.state.serverLocal && gApp.state.onlineCreate == 0) {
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
                                    .value(gApp.state.serverAddress)
                                    .placeholder("192.168.1.2:7777")
                                    .onChange([](const std::string& value) {
                                        gApp.state.serverAddress = value;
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
                                .selected(gApp.state.onlineCreate)
                                .onChange([](int value) {
                                    gApp.state.onlineCreate = value;
                                    gApp.state.onlineError.clear();
                                    gApp.state.setupScrollOffset = 0.0f;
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
                                    .value(gApp.state.playerCount).min(2).max(9)
                                    .onChange([](long long value) {
                                        gApp.state.playerCount = static_cast<int>(value);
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
                                    .selected(gApp.state.onlineBots)
                                    .onChange([](int value) {
                                        gApp.state.onlineBots = value;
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
                                    .selected(gApp.state.mode)
                                    .onChange([](int value) {
                                        gApp.state.mode = value;
                                    }).build();
                            });
                        });
                        rows.push_back([&](eui::Ui& rowUi, float width) {
                            setupRow(rowUi, metrics, "setup.chips", tr("Starting chips", "初始筹码"), width,
                                     [&](float controlWidth) {
                                components::stepper(rowUi, "setup.chips.stepper")
                                    .size(controlWidth, metrics.controlHeight)
                                    .fontSize(metrics.controlFont)
                                    .value(gApp.state.initialChips).step(50).min(50).max(5000)
                                    .onChange([](long long value) {
                                        gApp.state.initialChips = static_cast<int>(value);
                                    }).build();
                            });
                        });
                    };

                    if (gApp.state.onlineCreate == 1) {
                        rows.push_back([&](eui::Ui& rowUi, float width) {
                            setupRow(rowUi, metrics, "setup.net.code", tr("Room code", "房间码"), width,
                                     [&](float controlWidth) {
                                components::input(rowUi, "setup.net.code.input")
                                    .size(controlWidth, metrics.controlHeight)
                                    .fontSize(metrics.controlFont)
                                    .value(gApp.state.joinCode)
                                    .placeholder("1234")
                                    .onChange([](const std::string& value) {
                                        gApp.state.joinCode = value;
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
                                .selected(gApp.state.mode)
                                .onChange([](int value) {
                                    gApp.state.mode = value;
                                }).build();
                        });
                    });
                    rows.push_back([&](eui::Ui& rowUi, float width) {
                        setupRow(rowUi, metrics, "setup.players", tr("Players", "玩家人数"), width,
                                 [&](float controlWidth) {
                            components::stepper(rowUi, "setup.players.stepper")
                                .size(controlWidth, metrics.controlHeight)
                                .fontSize(metrics.controlFont)
                                .value(gApp.state.playerCount).min(2).max(9)
                                .onChange([](long long value) {
                                    gApp.state.playerCount = static_cast<int>(value);
                                    gApp.state.humanPlayerIndex = std::min(
                                        gApp.state.humanPlayerIndex,
                                        gApp.state.playerCount - 1);
                                }).build();
                        });
                    });
                    rows.push_back([&](eui::Ui& rowUi, float width) {
                        setupRow(rowUi, metrics, "setup.chips", tr("Starting chips", "初始筹码"), width,
                                 [&](float controlWidth) {
                            components::stepper(rowUi, "setup.chips.stepper")
                                .size(controlWidth, metrics.controlHeight)
                                .fontSize(metrics.controlFont)
                                .value(gApp.state.initialChips).step(50).min(50).max(5000)
                                .onChange([](long long value) {
                                    gApp.state.initialChips = static_cast<int>(value);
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
                if (gApp.state.onlineSelected) {
                    if (!gApp.state.onlineError.empty()) {
                        hint = gApp.state.onlineError;
                        hintColor = kRedHover;
                    } else if (gApp.state.serverLocal && gApp.state.onlineCreate == 0) {
                        hint = tr("A local server starts on this device when you create the room.", "创建房间时将在这台设备启动本地服务器。");
                    } else if (gApp.state.onlineCreate == 1) {
                        hint = gApp.state.serverLocal
                            ? tr("Join the existing local server; use the owner’s actual port and room code.", "加入本机已有服务器；请填写房主实际端口和房间码。")
                            : tr("Enter the 4-digit room code shared by the room owner.", "输入房主分享的 4 位数字房间码。");
                    } else {
                        hint = tr("Create a room on the gApp.remote server.", "在远程服务器上创建房间。");
                    }
                }
                text(formUi, "setup.hint", hint, innerWidth,
                     36.0f * metrics.scale, metrics.hintFont, hintColor);
                if (includeStart) {
                    components::button(formUi, "setup.start")
                        .size(innerWidth, 52.0f * metrics.scale)
                        .text(gApp.state.onlineSelected
                            ? (gApp.state.serverLocal && gApp.state.onlineCreate == 0
                                ? tr("Create local room", "创建本地房间")
                                : (gApp.state.onlineCreate == 1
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
                                    .offset(gApp.state.setupScrollOffset)
                                    .step(52.0f * metrics.scale)
                                    .scrollbarWidth(7.0f * metrics.scale)
                                    .scrollbarGap(5.0f * metrics.scale)
                                    .onChange([](float value) {
                                        gApp.state.setupScrollOffset = value;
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
                                            gApp.state.onlineSelected
                                                ? (gApp.state.onlineCreate == 1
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
                            .offset(gApp.state.setupScrollOffset).step(52.0f * metrics.scale)
                            .scrollbarWidth(7.0f * metrics.scale)
                            .scrollbarGap(5.0f * metrics.scale)
                            .onChange([](float value) { gApp.state.setupScrollOffset = value; })
                            .content([&](eui::Ui& contentUi, float contentWidth, float) {
                                composeForm(contentUi, contentWidth,
                                    setupFormHeight(metrics, contentWidth, true, setupRowCount(), twoColumns), true);
                            }).build();
                    }
                }).build();
        }).build();
}



}
