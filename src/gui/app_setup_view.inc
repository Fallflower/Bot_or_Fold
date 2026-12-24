// Included by app.cpp to keep the shared UI state in one translation unit.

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
