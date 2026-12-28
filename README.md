# Bot or Fold

**English** | [简体中文](README.md)

> 一款支持局域网多人联机的德州扑克游戏，内置会计算赔率的 Bot 对手，并可通过 MCP 接入 AI Agent。

**Bot or Fold** 使用 C++17 编写，采用**服务端权威**的在线多人架构。一台电脑或一台 Android 手机即可创建房间，2～9 名玩家通过局域网加入；没有足够真人时，还可以用 Bot 补满空座。

支持标准德州扑克与 Short Deck，提供桌面 GUI、终端 CLI、Android 客户端和 MCP Agent 桥接。界面内置 English / 中文双语，并默认跟随系统语言。

当前正式版本：**v1.2.0**。安装包见 [GitHub Releases](https://github.com/Fallflower/Bot_or_Fold/releases)。

详细操作步骤见 [中文使用手册](docs/user-guide.zh-CN.md)，其中重点说明了 Android 手机热点宿主与建房流程。

![游戏桌面展示](game_table.png "游戏桌面展示")

## 为什么选择 Bot or Fold

- **真人在线对战**：2～9 人房间，房主创建房间并分享 4 位数字房间码，其他玩家输入房号即可加入。
- **服务端权威**：牌局状态、行动合法性、计时和结算全部由服务器决定；每个客户端只收到自己可见的信息，隐藏底牌不会下发到客户端。
- **手机就是服务器**：Android 版本内置完整 server。打开手机热点，在本机创建房间，附近玩家连接热点即可加入，无需额外电脑或云服务器。
- **桌面与终端都能玩**：GUI 客户端适合完整牌桌体验；CLI 客户端适合无图形环境、远程终端或快速联调。
- **有判断力的 BotPlayer v4**：标准牌采用翻前范围表（100/200/300BB 深码、15-40BB 短码与 ≤15BB push/fold，含各类全下范围）、RangeModel 对手范围建模、范围加权确定性蒙特卡洛胜率、底池赔率与权益实现率，以及价值下注、半诈唬、C-bet、河牌诈唬和混合频率；可在房间中补满空座。
- **可接入 AI Agent**：内置 `holdem_agent` MCP 桥接服务器，支持 Claude Code、Codex 等支持 MCP 的 Agent 直接以玩家身份加入在线牌局；自动入座、准备、破产重买、房主自动开局和断线重连。
- **完整规则**：盲注、翻前/翻牌/转牌/河牌、All-in、主池/边池、短牌规则、平分底池、行动超时、断线重连和会话恢复。
- **中英双语**：GUI 首页可选择 `Language / 语言`，CLI 支持 `--lang auto|en|zh`；首次启动默认跟随系统语言。
- **可观察、可复盘**：服务器支持 HandHistory JSONL、连接/房间统计和可配置的行动超时，便于测试与运营。

## 在线架构

```text
┌──────────────────────┐
│  holdem_server       │  权威牌局状态 / 房间 / 计时 / 结算
│  （桌面或 Android）   │
└──────────┬───────────┘
           │  TCP + 4 字节大端长度前缀 + UTF-8 JSON
     ┌─────┴──────┬─────────────┐
     │            │             │
┌────▼────┐  ┌────▼────┐   ┌────▼────────┐
│ GUI     │  │ CLI     │   │ Android GUI │
│ 桌面客户端│  │ 终端客户端│   │ 同进程客户端 │
└─────────┘  └─────────┘   └─────────────┘
```

服务器是唯一的状态源。客户端不会在本地推进牌局；断线后通过 session token 恢复身份和房间。

## 快速开始：在线多人

### 1. 获取源码与构建

```bash
git clone --recurse-submodules https://github.com/Fallflower/Bot_or_Fold.git
cd Bot_or_Fold
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

默认会构建：

- `holdem_server`：权威服务器
- `holdem_gui`：图形客户端（Linux 下输出名为 `bot-or-fold`，macOS 下为 `Bot or Fold.app`）
- `holdem_cli`：终端客户端
- `holdem_agent`：MCP Agent 桥接（无头 stdio 服务器）

### 2. 启动服务器

从构建目录启动，`resources/` 已经由 CMake 复制到运行目录：

```bash
cd build
./holdem_server --bind 0.0.0.0 --port 7777
```

Windows 下对应：

```powershell
cd build
.\holdem_server.exe --bind 0.0.0.0 --port 7777
```

局域网内的其他设备使用运行服务器的机器 IP，例如 `192.168.1.20:7777`。如果系统防火墙拦截端口，需要放行 TCP 7777。

### 3. 启动 GUI 客户端

```bash
cd build
./bot-or-fold
```

进入设置页：

1. 游玩模式选择“在线（Online）”；
2. 服务器选择“远程（Remote）”；
3. 填写 `服务器IP:7777`；
4. 一名玩家选择“创建房间（Create room）”，其他玩家填写 4 位房间码后选择“加入房间（Join room）”；
5. 房主创建后自动入座并准备；客人入座、准备后，由房主开始游戏。

Linux 可执行文件名为 `bot-or-fold`，macOS 为 `Bot or Fold.app`，Windows 为 `Bot or Fold.exe`。

### 4. 启动 CLI 客户端

```bash
# 加入已有房间
./holdem_cli --connect 192.168.1.20:7777 --room 1234 --name Alice

# 创建 6 人房，并用 Bot 补满空座
./holdem_cli --connect 192.168.1.20:7777 --name Alice \
    --create --seats 6 --bots

# 中文界面
./holdem_cli --connect 127.0.0.1:7777 --name 小明 --lang zh
```

不带 `--connect` 直接运行 `holdem_cli` 仍可进入离线单人模式。

## Android：手机热点宿主

Android 版本集成了 server 与 client，不需要另开服务器：

1. 打开手机热点，让附近的设备连接；
2. 游戏中进入“在线（Online）”，将“服务器（Server）”选择为“本地（Local）”；
3. 设置座位、机器人、模式和筹码，点击“创建本地房间（Create local room）”；
4. 房间会显示 `Host/主机 <手机热点IP>:<实际端口>` 和 4 位房间码；
5. 其他玩家选择“远程（Remote）”，填写这个 `IP:端口`，再输入房间码加入。

详细构建与热点说明见 [Android/README.md](Android/README.md)。

## 界面语言

- GUI 设置页顶部提供 `Language / 语言`：`English` / `中文`。
- 首次启动没有保存设置时，自动跟随系统语言。
- 选择会保存到运行目录的 `holdem_settings.txt`，下次启动恢复。
- CLI 使用 `--lang auto|en|zh`；未指定时读取 `HOLDEM_LANG`、`LANG`/`LC_ALL` 等系统设置。

## 游戏模式

| 模式 | 牌组 | 主要区别 |
|---|---|---|
| Standard | 52 张，2～A | 标准德州扑克规则 |
| Short Deck | 36 张，6～A | 移除 2～5，并使用适配短牌的顺子与牌型规则 |

两种模式都支持完整的下注、All-in、边池、计分和结算流程。

## BotPlayer v4：基线策略

标准牌 BotPlayer 采用“**翻前范围表 + RangeModel 对手建模 + 范围加权确定性胜率 + 底池赔率/权益实现率 + 混合频率**”的稳健基线策略：

- **翻前范围表**：按位置、翻前动作和有效筹码深度查表，覆盖 100/200/300BB 深码、15-40BB 短码与 ≤15BB push/fold，并含各类全下（open shove / 3bet shove / call shove）范围；包含开局、隔离 limper、3bet/4bet、防守和跟注范围。加注尺度采用 commit-aware：当投入接近套池时直接全下，避免留下尴尬短筹码。
- **RangeModel 对手建模**：根据每个未弃牌对手的翻前/翻后行动重建其起手范围并随街收窄，供胜率模拟与决策参考。
- **范围加权确定性胜率**：`Game::calcEquity` / `calcRangeEquity` 对标准牌按对手范围均匀采样两牌组合做蒙特卡洛模拟；随机流按模拟下标派生（splitmix64），胜率累加固定求和顺序，结果与线程数完全无关。
- **翻后决策**：共享 `holdemPostflop` 模块分析牌面纹理（干/动态/连张/同花/轮子）与听牌 outs，结合底池赔率、权益实现率、SPR、位置，决定价值下注/加注、半诈唬、C-bet 与弃牌/跟注；面对全下或大额承诺时按权益与赔率决策。
- **下注尺度与混合**：干/湿牌面使用不同 C-bet 尺度；边界手牌和 3bet 诈唬牌按频率混合，河牌诈唬采用理论比例；短码自动转为 push/fold 或全下。
- **对手统计适配（预留）**：`gameInfo` 携带 `OpponentProfile`（vpip/pfr/aggression/foldToCbet），由服务端/session 在两手之间累计注入；默认中性（全 0）时行为与基线完全一致。启用后做三项有限调整：对高侵略性对手降低价值下注阈值并调高跟注保证金、对高 fold-to-cbet 对手提高 C-bet 频率、对跟注站（高 VPIP+低 PFR）降低诈唬频率。跨手持久化与协议扩展另行评审。
- **短牌**：Short Deck 暂时保留原有决策树，后续再单独适配基线参数。

Bot 可以参与离线牌局，也可以在在线房间中补满空座。

## 本地测试与快速运行（macOS）

本地测试不需要每次打包 DMG 再安装：

```bash
# 首次初始化 GUI 子模块
git submodule update --init --recursive

# 构建并运行 GUI（增量构建，直接运行构建目录里的 .app）
cmake -S . -B build-mac -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build-mac --target holdem_gui -j
open "build-mac/Bot or Fold.app"
```

只跑逻辑测试可以不构建 GUI：

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DHOLDEM_BUILD_GUI=OFF
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## 服务器选项

`holdem_server --help` 可查看完整参数，常用选项包括：

```bash
--bind ADDRESS             监听地址（默认 0.0.0.0）
--port PORT                TCP 端口（默认 7777）
--resources DIR            牌型表资源目录
--hand-history PATH        HandHistory JSONL 输出
--max-rooms N              最大房间数
--max-connections N        最大连接数
--action-timeout-ms MS     真人行动超时
--reconnect-grace-ms MS    断线重连宽限期
--session-ttl-ms MS        断线会话保留时间
```

服务器支持房间码加入、房主开始/下一手、行动超时、断线重连、会话恢复、座位切换冷却、准备冷却、坐出/重新买入以及 Bot 补位。

## 本地一键联调

启动 1 个服务器、3 个 GUI 和 1 个 CLI（Dave）：

```bash
cmake --build build --target run_demo
```

或直接运行脚本：

```bash
scripts/run_local_match.sh --port 7777
```

脚本会把每个客户端的日志、HandHistory 和会话文件放进独立临时目录，`Ctrl+C` 统一关闭。参数说明：

```bash
scripts/run_local_match.sh --help
scripts/run_local_match.sh --port 7800 --gui-names A,B,C --cli-name D
```

### 九人联调：5 个 GUI + 4 个 CLI

```bash
scripts/run_full_table.sh
```

脚本依次启动五个 GUI 和四个 CLI。第一个 GUI 自动创建九人房，其余客户端
收到服务端入房确认后才启动下一位；四个 CLI 默认各自打开终端。第一个 GUI 玩家
建房后自动入座并准备；其余玩家入座、准备后，由房主开始游戏。配置和会话各自隔离，
Ctrl+C 统一清理本轮进程。
原有 `run_local_match.sh` 保留三 GUI、一 CLI 的手动联调方式。

```bash
# 改用空闲端口
scripts/run_full_table.sh --port 7800
# 自动验证全部入房后退出；CLI 使用后台伪终端
scripts/run_full_table.sh --no-terminal --smoke-test --port 7800
```

需要 Python 3、util-linux `script`；交互模式还需要 `x-terminal-emulator`。
`--gui-names` 接受五个逗号分隔的名字，`--cli-names` 接受四个；更多选项见 `--help`。
GUI 联调环境变量 `BOT_OR_FOLD_AUTO_ROOM=create|join` 可自动发起建房或加入，
`BOT_OR_FOLD_ROOM` 指定房间码，`BOT_OR_FOLD_SERVER` 指定服务器地址，
`BOT_OR_FOLD_LOCAL=1` 选择本地模式。`BOT_OR_FOLD_READY_FILE` 在服务端确认入房后
写入房号，供脚本同步启动；它不包含会话令牌。

在 GUI 中选择“本地 → 加入房间”会连接本机已有的服务器，不再启动新的服务器。
默认连接 `127.0.0.1:7777`；如果房主因端口占用使用了其他端口，请在地址栏填写
`127.0.0.1:实际端口`，再输入该服务器上的房间码。跨设备加入仍选择远程并填写房主地址。

## 接入 Agent：MCP 桥接（holdem_agent）

`holdem_agent` 是一个无头的 MCP stdio 服务器，让 Claude Code、Codex 等支持 MCP
的 Agent 直接以玩家身份接入在线牌局，而不需要通过 PTY 操作 CLI 界面。它复用现有
服务端协议与 `RemoteSession`，仍然是普通在线客户端，只拿到自己座位的脱敏视图。

构建后（默认开启，目标名 `holdem_agent`）在 MCP 客户端中配置：

```bash
claude mcp add holdem-agent -- /绝对路径/Bot_or_Fold/build/holdem_agent
```

或通用配置：

```json
{
  "mcpServers": {
    "holdem-agent": { "command": "/绝对路径/Bot_or_Fold/build/holdem_agent" }
  }
}
```

典型用法：

1. 启动服务器（LLM 每回合决策较慢，建议调大行动超时）：

   ```bash
   ./holdem_server --action-timeout-ms 120000
   ```

2. 让 Agent 加入你创建的房间，或让 Agent 自己开房：

   - 加入：`holdem_connect { "port": 7777, "name": "Agent", "room_code": "1234" }`
   - 开房：`holdem_connect { "port": 7777, "name": "Agent", "create": { "max_seats": 6, "fill_with_bots": true } }`

3. Agent 循环调用 `holdem_wait` 等待自己的回合或本手结算，在 `my_turn` 时根据
   `state.hand.me.decision` 调用 `holdem_act`（`fold` / `call` / `check` / `raise` /
   `all_in`）。

可用工具：

| 工具 | 作用 |
|---|---|
| `holdem_connect` | 连接服务器、握手、建房或入房；自动入座、准备、破产重买、房主自动开局、断线重连 |
| `holdem_wait` | 阻塞等待 `my_turn` / `hand_result` / `error` / `disconnected` / `timeout` |
| `holdem_state` | 返回精简决策视图：底牌、公共牌、底池、玩家筹码与行动、合法动作、本手行动日志 |
| `holdem_act` | 提交行动；`raise` 支持 `amount`（本次投入总数，含跟注部分）或 `raise_to`（本街加注后的总投入） |
| `holdem_room` | 手动 `sit` / `stand` / `ready` / `unready` / `start` / `next_hand` / `rebuy` / `create_room` / `join_room` |
| `holdem_disconnect` | 断开连接 |

说明：

- 服务端默认每手结算后会延迟自动开始下一手（`--next-hand-delay-ms` 可调），房主
  无需手动 `next_hand`；首次开局仍由房主触发（`holdem_agent` 在 `auto_start` 开启
  且自己是房主时会自动发送）。
- 行动超时可用服务端参数 `--action-timeout-ms` 放宽；超时后服务端自动过牌或弃牌。
- 桥接只会读取当前座位的个人视图，隐藏底牌不会下发；`actionLogComplete` 为
  `false` 表示中间有广播未被观察到（如断线重连），此时翻后建议使用 `amount`
  而非 `raise_to`。

## 下载与发布

正式版本发布在 [GitHub Releases](https://github.com/Fallflower/Bot_or_Fold/releases)。v1.2.0 提供：

| 平台 | 发布文件 | 说明 |
|---|---|---|
| Windows | `Bot-or-Fold-1.2.0-Windows-x86_64.zip` | 便携版，解压即用 |
| Linux | `Bot-or-Fold-1.2.0-Linux-x86_64.AppImage` | 需要 `chmod +x` |
| macOS (Apple Silicon) | `Bot-or-Fold-1.2.0-macOS-arm64.dmg` | 可选产物：macOS runner 可用且编译成功时随 Release 提供，否则从源码构建 |
| Android | `Bot-or-Fold-1.2.0-Android-arm64-v8a.apk` | Android 8.0+，arm64，Vulkan |

版本详情与安装说明见 [v1.2.0 发行说明](docs/release-notes/v1.2.0.md)。

发布流程由 GitHub Actions 驱动：

- 推送 `v*` tag 或手动触发 `Release` workflow；
- 先构建并运行 Linux 上的全部 CTest；
- 通过后由 **Matrix** 并行执行 Linux AppImage、Windows portable ZIP 和 Android APK 三个打包任务；macOS arm64 DMG 为独立可选任务（`continue-on-error`），编译成功则随 Release 附上，失败或超时则跳过；
- 测试与三个必备平台全部成功后（macOS 可选任务无论成败），创建 GitHub Release，并附上 `SHA256SUMS.txt`。

版本号只有一个来源：仓库根目录的 [VERSION](VERSION)。tag 必须与它一致，预发布 tag 可以带后缀（例如 `v1.1.0-rc.1`）。Android 的具体 SDK/NDK/Gradle 要求见 [Android/README.md](Android/README.md)。

## 测试

```bash
cmake --build build -j 4
ctest --test-dir build --output-on-failure
```

CI 中的 `Release` workflow 使用 Release 配置构建非 GUI 目标并执行同一套 CTest；本地开发也可用上述命令快速回归。

项目测试覆盖：

- 核心牌局与快照脱敏、标准牌/Short Deck 牌型评估与结算；
- BotPlayer v4 基线策略：翻前范围解析/查表（含 300BB 与 40BB 短码/全下范围）、RangeModel 行动→范围收窄、holdemPostflop 牌面纹理与听牌 outs、范围加权确定性胜率、翻后赔率与价值下注/弃牌决策；
- OpponentProfile 对手统计适配回归（中性画像不改变基线；高侵略性/高 fold-to-cbet/跟注站三项调整）与全 Bot 自对弈冒烟测试（固定种子 100 手：合法动作、筹码守恒、边池/摊牌不崩、无死循环）；
- MCP Agent 桥接：自动入座/准备、自动开局、行动循环、错误恢复与两手连续结算；
- 协议编解码、TCP framing、慢客户端隔离；
- 大厅、房间规则、行动计时、重连与会话；
- 服务端多人集成、多房间 soak、Android 本地宿主；
- CLI 中文 PTY 长链同步回归（107 项检查）。

## 项目结构

```text
include/              公共接口、协议与翻前范围表
include/holdem/agent/ MCP Agent 会话接口
src/                  牌局、牌型、Bot 基线策略、控制器
src/server/           权威服务器、房间、牌桌、HandHistory
src/client/           在线客户端会话
src/agent/            MCP stdio 桥接服务器
src/gui/              EUI-NEO GUI
src/cli/              离线/在线 CLI
resources/            牌型表运行时资源
Android/              Android Gradle/CMake 打包工程
docs/release-notes/   各版本发行说明
VERSION               发布版本号唯一来源
tests/                单元、集成、PTY 与 soak 测试
```

## 致谢

- [EUI-NEO](https://github.com/sudoevolve/EUI-NEO) — 本项目 GUI 使用的现代 C++ UI 框架，由 **sudoevolve** 开发并开源，为 C++ 桌面界面提供了简洁而现代的实现方案。

## 开源许可与使用声明

Copyright (C) 2026 Fallflower 和贡献者。
本项目原创代码采用 **GNU Affero General Public License v3.0（AGPL-3.0-only）**，
完整条款见 [LICENSE](LICENSE)。第三方代码、字体及其他第三方资源仍遵循各自许可，
详见 [第三方声明](THIRD_PARTY_NOTICES.md)，不因本项目授权而变更。

本项目完全免费、免注册登录、没有充值渠道，仅供娱乐和技术交流。
**不提倡赌博，请勿使用本软件赌博或从事任何违法活动。**
这是项目的使用倡议，不构成 AGPL 的附加许可限制，也不替代使用者应承担的法律责任。

分发软件或修改版时，请按 AGPL 提供对应源码并保留许可及版权声明。
修改后的程序通过网络提供交互服务时，还须按 AGPL 第 13 条向交互用户提供
获取对应源码的机会。开源许可允许商业使用，并不要求所有衍生版本永远免费。

对应版本的完整源码包（包含 EUI-NEO 子模块）随
[Release](https://github.com/Fallflower/Bot_or_fold/releases) 提供；也可以执行：

```bash
git clone --recurse-submodules --branch v1.2.0 https://github.com/Fallflower/Bot_or_fold.git
```

源码包内含构建脚本，桌面构建方法见本文，Android 构建方法见 [Android/README.md](Android/README.md)。
