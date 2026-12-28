# Bot or Fold

**English** | [简体中文](README.md)

> A LAN multiplayer Texas Hold'em game with pot-odds-aware Bot opponents and an MCP bridge for AI agents.

**Bot or Fold** is written in C++17 and uses a **server-authoritative** online multiplayer architecture. A single PC or Android phone can host a room, and 2–9 players can join over the local network. When there aren't enough human players, bots can fill the empty seats.

It supports both standard Texas Hold'em and Short Deck, with a desktop GUI, terminal CLI, Android client, and MCP Agent bridge. The interface is available in both English and Chinese and follows the system language by default.

Current stable version: **v1.2.0**. Installers are available on [GitHub Releases](https://github.com/Fallflower/Bot_or_Fold/releases).

For detailed instructions, see the [English User Guide](docs/user-guide.en.md) (also available in [简体中文](docs/user-guide.zh-CN.md)), which focuses on Android hotspot hosting and room creation.

![Game table](game_table.png "Game table")

## Why Bot or Fold

- **Real online multiplayer**: 2–9 player rooms. The host creates a room and shares a 4-digit room code; other players join by entering that code.
- **Server-authoritative**: game state, action legality, timers, and settlement are all determined by the server. Each client only receives the information visible to its own seat; hidden hole cards are never sent to clients.
- **Your phone is the server**: the Android build includes the full server. Turn on your phone's hotspot, create a room locally, and nearby players can join over the hotspot with no extra PC or cloud server.
- **Desktop and terminal support**: the GUI client provides the full table experience; the CLI client is ideal for headless environments, remote terminals, or quick integration testing.
- **BotPlayer v4 with real decision-making**: standard games use preflop range charts (100/200/300BB deep stacks, 15–40BB short stacks, and ≤15BB push/fold, including all-in ranges), RangeModel opponent range tracking, range-weighted deterministic Monte Carlo equity, pot odds and equity realization, plus value betting, semi-bluffing, c-bets, river bluffs, and mixed frequencies. Bots can fill empty seats in a room.
- **AI Agent integration**: the built-in `holdem_agent` MCP bridge server lets MCP-capable agents such as Claude Code and Codex join online games as players, with automatic seating, readying, rebuying after busting, host auto-start, and reconnect handling.
- **Complete rules**: blinds, preflop/flop/turn/river, all-in, main/side pots, Short Deck rules, split pots, action timeouts, reconnect, and session recovery.
- **Bilingual UI**: the GUI setup screen offers `Language / 语言`, and the CLI supports `--lang auto|en|zh`; on first launch, the interface follows the system language by default.
- **Observable and reviewable**: the server supports HandHistory JSONL output, connection/room statistics, and configurable action timeouts for testing and operations.

## Online Architecture

```text
┌──────────────────────┐
│  holdem_server       │  Authoritative game state / rooms / timers / settlement
│  (Desktop or Android)│
└──────────┬───────────┘
           │  TCP + 4-byte big-endian length prefix + UTF-8 JSON
     ┌─────┴──────┬─────────────┐
     │            │             │
┌────▼────┐  ┌────▼────┐   ┌────▼────────┐
│ GUI     │  │ CLI     │   │ Android GUI │
│ Desktop │  │ Terminal│   │ In-process  │
│ client  │  │ client  │   │ client      │
└─────────┘  └─────────┘   └─────────────┘
```

The server is the single source of truth. Clients never advance the game locally; after disconnecting, they restore their identity and room via a session token.

## Quick Start: Online Multiplayer

### 1. Clone and build

```bash
git clone --recurse-submodules https://github.com/Fallflower/Bot_or_Fold.git
cd Bot_or_Fold
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

This builds the following targets by default:

- `holdem_server`: authoritative server
- `holdem_gui`: graphical client (named `bot-or-fold` on Linux and `Bot or Fold.app` on macOS)
- `holdem_cli`: terminal client
- `holdem_agent`: MCP Agent bridge (headless stdio server)

### 2. Start the server

Start it from the build directory; `resources/` has already been copied there by CMake:

```bash
cd build
./holdem_server --bind 0.0.0.0 --port 7777
```

On Windows:

```powershell
cd build
.\holdem_server.exe --bind 0.0.0.0 --port 7777
```

Other devices on the LAN should use the IP address of the machine running the server, for example `192.168.1.20:7777`. If the system firewall blocks the port, allow TCP 7777.

### 3. Start the GUI client

```bash
cd build
./bot-or-fold
```

On the setup screen:

1. Set Play mode to **Online**;
2. Set Server to **Remote**;
3. Enter `server-ip:7777`;
4. One player selects **Create room**, while the others enter the 4-digit room code and select **Join room**;
5. The host is seated and ready automatically after creating the room; guests sit and ready up, then the host starts the game.

The executable is named `bot-or-fold` on Linux, `Bot or Fold.app` on macOS, and `Bot or Fold.exe` on Windows.

### 4. Start the CLI client

```bash
# Join an existing room
./holdem_cli --connect 192.168.1.20:7777 --room 1234 --name Alice

# Create a 6-seat room and fill empty seats with bots
./holdem_cli --connect 192.168.1.20:7777 --name Alice \
    --create --seats 6 --bots

# Chinese interface
./holdem_cli --connect 127.0.0.1:7777 --name XiaoMing --lang zh
```

Running `holdem_cli` without `--connect` still enters offline single-player mode.

## Android: Phone Hotspot Host

The Android build integrates both server and client, so no separate server is needed:

1. Turn on your phone's hotspot and let nearby devices connect;
2. In the game, select **Online** and set **Server** to **Local**;
3. Configure seats, bots, game mode, and starting chips, then tap **Create local room**;
4. The room displays `Host <hotspot-ip>:<actual-port>` and a 4-digit room code;
5. Other players select **Remote**, enter that `IP:port`, and then the room code to join.

See [Android/README.md](Android/README.md) for detailed build and hotspot instructions.

## Interface Language

- The GUI setup screen has `Language / 语言` at the top: `English` / `中文`.
- On first launch, when no settings have been saved, the interface follows the system language automatically.
- The selection is saved to `holdem_settings.txt` in the working directory and restored on the next launch.
- The CLI uses `--lang auto|en|zh`; when omitted, it reads `HOLDEM_LANG`, `LANG`/`LC_ALL`, and other system settings.

## Game Modes

| Mode | Deck | Key differences |
|---|---|---|
| Standard | 52 cards, 2–A | Standard Texas Hold'em rules |
| Short Deck | 36 cards, 6–A | Removes 2–5 and uses Short Deck straight and hand rankings |

Both modes support the full betting, all-in, side-pot, scoring, and settlement flow.

## BotPlayer v4: Baseline Strategy

The standard-game BotPlayer uses a stable baseline built from **preflop range charts + RangeModel opponent modeling + range-weighted deterministic equity + pot odds/equity realization + mixed frequencies**:

- **Preflop range charts**: lookup by position, preflop action, and effective stack depth. Covers 100/200/300BB deep stacks, 15–40BB short stacks, and ≤15BB push/fold, including open shove, 3-bet shove, and call shove ranges; includes open, limp isolation, 3-bet/4-bet, defend, and call ranges. Raise sizing is commit-aware: when the investment approaches commitment, it shoves directly to avoid leaving an awkward short stack.
- **RangeModel opponent modeling**: reconstructs each live opponent's starting range from their preflop and postflop actions and narrows it street by street, feeding equity simulations and decisions.
- **Range-weighted deterministic equity**: `Game::calcEquity` / `calcRangeEquity` runs Monte Carlo simulations for standard games by sampling two-card combinations uniformly from opponent ranges; the random stream is derived from the simulation index (splitmix64), and equity accumulation uses a fixed summation order, making the result independent of thread count.
- **Postflop decisions**: the shared `holdemPostflop` module analyzes board texture (dry/dynamic/connected/flush/wheel) and draw outs, combining pot odds, equity realization, SPR, and position to choose value bets/raises, semi-bluffs, c-bets, and folds/calls; facing all-ins or large commitments, it decides from equity versus pot odds.
- **Bet sizing and mixing**: dry and wet boards use different c-bet sizings; marginal hands and 3-bet bluffs mix by frequency, and river bluffs use theoretical ratios; short stacks automatically switch to push/fold or all-in.
- **Opponent stat adaptation (reserved)**: `gameInfo` carries `OpponentProfile` (vpip/pfr/aggression/foldToCbet), accumulated and injected by the server/session between hands; with the default neutral profile (all zeros), behavior is identical to the baseline. When enabled, it makes three limited adjustments: lower the value-bet threshold and raise the call margin against highly aggressive opponents, raise c-bet frequency against high fold-to-cbet opponents, and reduce bluff frequency against calling stations (high VPIP + low PFR). Cross-hand persistence and protocol extensions will be reviewed separately.
- **Short Deck**: Short Deck temporarily keeps the existing decision tree; baseline parameters will be adapted separately later.

Bots can play offline games or fill empty seats in an online room.

## Local Testing and Quick Run (macOS)

Local testing does not require packaging and installing a DMG each time:

```bash
# Initialize GUI submodules on first use
git submodule update --init --recursive

# Build and run the GUI (incremental build, run the .app from the build directory)
cmake -S . -B build-mac -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build-mac --target holdem_gui -j
open "build-mac/Bot or Fold.app"
```

To run logic tests only, skip the GUI:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DHOLDEM_BUILD_GUI=OFF
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## Server Options

`holdem_server --help` shows all options; common ones include:

```bash
--bind ADDRESS             Listen address (default 0.0.0.0)
--port PORT                TCP port (default 7777)
--resources DIR            Hand-ranking table resource directory
--hand-history PATH        HandHistory JSONL output
--max-rooms N              Maximum number of rooms
--max-connections N        Maximum number of connections
--action-timeout-ms MS     Human action timeout
--reconnect-grace-ms MS    Reconnect grace period
--session-ttl-ms MS        Disconnected session retention period
```

The server supports joining via room code, host start/next hand, action timeouts, reconnect, session recovery, seat-change cooldown, ready cooldown, sit-out/rebuy, and bot seat filling.

## Local One-Command Integration

Start 1 server, 3 GUI clients, and 1 CLI client (Dave):

```bash
cmake --build build --target run_demo
```

Or run the script directly:

```bash
scripts/run_local_match.sh --port 7777
```

The script puts each client's logs, HandHistory, and session files in a separate temporary directory; `Ctrl+C` closes everything. Script options:

```bash
scripts/run_local_match.sh --help
scripts/run_local_match.sh --port 7800 --gui-names A,B,C --cli-name D
```

### Nine-player integration: 5 GUIs + 4 CLIs

```bash
scripts/run_full_table.sh
```

The script starts five GUI clients and four CLI clients in order. The first GUI automatically creates a nine-player room, and each remaining client starts only after the previous one is confirmed seated by the server; the four CLI clients open their own terminals by default. The first GUI player is seated and ready after creating the room; once the remaining players sit and ready up, the host starts the game. Each client's configuration and session are isolated, and `Ctrl+C` cleans up all processes in the run. The original `run_local_match.sh` remains available for manual 3-GUI, 1-CLI integration runs.

```bash
# Use a free port
scripts/run_full_table.sh --port 7800
# Verify that everyone joins, then exit; the CLI uses a background pseudo-terminal
scripts/run_full_table.sh --no-terminal --smoke-test --port 7800
```

Requires Python 3 and util-linux `script`; interactive mode also requires `x-terminal-emulator`. `--gui-names` accepts five comma-separated names, and `--cli-names` accepts four; see `--help` for more options. The GUI integration environment variable `BOT_OR_FOLD_AUTO_ROOM=create|join` triggers room creation or joining automatically, `BOT_OR_FOLD_ROOM` sets the room code, `BOT_OR_FOLD_SERVER` sets the server address, and `BOT_OR_FOLD_LOCAL=1` selects local mode. `BOT_OR_FOLD_READY_FILE` writes the room code after the server confirms the join so scripts can synchronize startup; it does not contain a session token.

Selecting "Local → Join room" in the GUI connects to an existing local server instead of starting a new one. It connects to `127.0.0.1:7777` by default; if the host fell back to another port, enter `127.0.0.1:<actual-port>` in the address field and then the room code for that server. Cross-device joins still use Remote with the host's address.

## Agent Integration: MCP Bridge (holdem_agent)

`holdem_agent` is a headless MCP stdio server that lets MCP-capable agents such as Claude Code and Codex join online games as players without driving the CLI through a PTY. It reuses the existing server protocol and `RemoteSession`, remaining an ordinary online client that only receives its own seat's redacted view.

After building (enabled by default, target name `holdem_agent`), configure it in your MCP client:

```bash
claude mcp add holdem-agent -- /absolute/path/Bot_or_Fold/build/holdem_agent
```

Or use the generic configuration:

```json
{
  "mcpServers": {
    "holdem-agent": { "command": "/absolute/path/Bot_or_Fold/build/holdem_agent" }
  }
}
```

Typical usage:

1. Start the server (LLM decisions are slower per turn, so consider raising the action timeout):

   ```bash
   ./holdem_server --action-timeout-ms 120000
   ```

2. Have the Agent join a room you created, or create its own room:

   - Join: `holdem_connect { "port": 7777, "name": "Agent", "room_code": "1234" }`
   - Create: `holdem_connect { "port": 7777, "name": "Agent", "create": { "max_seats": 6, "fill_with_bots": true } }`

3. The Agent loops on `holdem_wait` until its turn or hand settlement, then on `my_turn` calls `holdem_act` (`fold` / `call` / `check` / `raise` / `all_in`) using `state.hand.me.decision`.

Available tools:

| Tool | Purpose |
|---|---|
| `holdem_connect` | Connect to the server, handshake, create or join a room; automatically sits, readies, rebuys after busting, auto-starts as host, and reconnects |
| `holdem_wait` | Block until `my_turn` / `hand_result` / `error` / `disconnected` / `timeout` |
| `holdem_state` | Return a compact decision view: hole cards, community cards, pot, player stacks and actions, legal actions, and this hand's action log |
| `holdem_act` | Submit an action; `raise` supports `amount` (total chips put in this action, including the call portion) or `raise_to` (total invested on this street after raising) |
| `holdem_room` | Manually `sit` / `stand` / `ready` / `unready` / `start` / `next_hand` / `rebuy` / `create_room` / `join_room` |
| `holdem_disconnect` | Disconnect |

Notes:

- By default the server automatically starts the next hand after a settlement with a delay (configurable via `--next-hand-delay-ms`), so the host does not need to call `next_hand` manually; the first hand is still started by the host (when `auto_start` is enabled and the agent is the host, `holdem_agent` sends it automatically).
- The action timeout can be relaxed with `--action-timeout-ms`; on timeout the server automatically checks or folds.
- The bridge only reads the current seat's private view, and hidden hole cards are never sent; when `actionLogComplete` is `false`, some broadcast was missed (such as during a reconnect), so postflop actions should prefer `amount` over `raise_to`.

## Downloads and Releases

Stable releases are published on [GitHub Releases](https://github.com/Fallflower/Bot_or_Fold/releases). v1.2.0 provides:

| Platform | Release file | Notes |
|---|---|---|
| Windows | `Bot-or-Fold-1.2.0-Windows-x86_64.zip` | Portable build; unzip and run |
| Linux | `Bot-or-Fold-1.2.0-Linux-x86_64.AppImage` | Requires `chmod +x` |
| macOS (Apple Silicon) | `Bot-or-Fold-1.2.0-macOS-arm64.dmg` | Optional artifact: included with the Release when the macOS runner is available and the build succeeds; otherwise build from source |
| Android | `Bot-or-Fold-1.2.0-Android-arm64-v8a.apk` | Android 8.0+, arm64, Vulkan |

See the [v1.2.0 release notes](docs/release-notes/v1.2.0.md) for version details and installation instructions.

Releases are driven by GitHub Actions:

- Push a `v*` tag or manually trigger the `Release` workflow;
- First build and run the full CTest suite on Linux;
- On success, a **Matrix** runs the Linux AppImage, Windows portable ZIP, and Android APK packaging jobs in parallel; the macOS arm64 DMG is a separate optional job (`continue-on-error`) that is attached to the Release if it builds successfully and skipped on failure or timeout;
- Once tests and the three required platforms succeed (regardless of the optional macOS job), a GitHub Release is created with `SHA256SUMS.txt`.

The version number has a single source: [VERSION](VERSION) in the repository root. Tags must match it, and prerelease tags may have a suffix (for example `v1.1.0-rc.1`). See [Android/README.md](Android/README.md) for specific Android SDK/NDK/Gradle requirements.

## Tests

```bash
cmake --build build -j 4
ctest --test-dir build --output-on-failure
```

The `Release` workflow in CI builds non-GUI targets in Release configuration and runs the same CTest suite; the same local commands can be used for quick regression checks.

Test coverage includes:

- Core gameplay and snapshot redaction, standard/Short Deck hand evaluation and settlement;
- BotPlayer v4 baseline strategy: preflop range parsing/lookup (including 300BB and 40BB short-stack/all-in ranges), RangeModel action→range narrowing, holdemPostflop board texture and draw outs, range-weighted deterministic equity, postflop odds and value-bet/fold decisions;
- OpponentProfile adaptation regressions (neutral profile leaves the baseline unchanged; high-aggression / high-fold-to-cbet / calling-station adjustments) and an all-bot self-play smoke test (100 hands with a fixed seed: legal actions, chip conservation, no side-pot/showdown crashes, no infinite loops);
- MCP Agent bridge: automatic seating/readying, auto-start, action loop, error recovery, and two consecutive hand settlements;
- Protocol encoding, TCP framing, and slow-client isolation;
- Lobby, room rules, action timers, reconnect, and sessions;
- Multi-client server integration, multi-room soak, and Android local host;
- CLI Chinese PTY long-chain synchronization regression (107 checks).

## Project Structure

```text
include/              Public interfaces, protocol, and preflop range charts
include/holdem/agent/ MCP Agent session interface
src/                  Game engine, hand evaluation, Bot baseline strategy, controllers
src/server/           Authoritative server, rooms, tables, HandHistory
src/client/           Online client sessions
src/agent/            MCP stdio bridge server
src/gui/              EUI-NEO GUI
src/cli/              Offline/online CLI
resources/            Hand-ranking runtime resources
Android/              Android Gradle/CMake packaging project
docs/release-notes/   Release notes by version
VERSION               Single source of the release version
tests/                Unit, integration, PTY, and soak tests
```

## Acknowledgments

- [EUI-NEO](https://github.com/sudoevolve/EUI-NEO) — the modern C++ UI framework used by the project GUI, developed and open-sourced by **sudoevolve**, providing a clean and modern implementation for C++ desktop interfaces.

## Open Source License and Usage Notice

Copyright (C) 2026 Fallflower and contributors.
Original project code is licensed under the **GNU Affero General Public License v3.0 (AGPL-3.0-only)**;
see [LICENSE](LICENSE) for the full terms. Third-party code, fonts, and other third-party resources
remain under their respective licenses, as detailed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md),
and are not changed by this project's license.

This project is completely free, requires no registration or login, has no payment channels, and is
provided for entertainment and technical exchange only.
**Gambling is discouraged; do not use this software for gambling or any illegal activity.**
This is a usage guideline for the project, not an additional license restriction of the AGPL, and it does not replace any legal responsibilities of users.

When distributing the software or modified versions, provide the corresponding source code under the AGPL and retain the license and copyright notices.
If a modified version provides an interactive service over a network, you must also offer users an opportunity to obtain the corresponding source code under AGPL Section 13.
The open source license permits commercial use and does not require all derivative versions to remain free forever.

The complete source package for the corresponding version (including the EUI-NEO submodule) is provided with each
[Release](https://github.com/Fallflower/Bot_or_fold/releases); alternatively run:

```bash
git clone --recurse-submodules --branch v1.2.0 https://github.com/Fallflower/Bot_or_fold.git
```

The source package includes build scripts. See this document for desktop builds and [Android/README.md](Android/README.md) for Android builds.
