# Bot or Fold User Guide

**English** | [简体中文](user-guide.zh-CN.md)

Applies to version: **v1.2.0**
Scope: LAN multiplayer Texas Hold'em, with a focus on the complete **Android phone hotspot host + local server + room creation** workflow.

---

## Table of Contents

1. [Understand Three Things First](#1-understand-three-things-first)
2. [Android Installation](#2-android-installation)
3. [Android Hotspot Host: From Zero to a Game](#3-android-hotspot-host-from-zero-to-a-game)
4. [Settings Reference](#4-settings-reference)
5. [Room Screen Reference](#5-room-screen-reference)
6. [Table Controls](#6-table-controls)
7. [Other Devices Joining](#7-other-devices-joining)
8. [Troubleshooting](#8-troubleshooting)
9. [Network and Security](#9-network-and-security)
10. [Offline Practice](#10-offline-practice)
11. [FAQ](#11-faq)
12. [One-Page Quick Reference](#12-one-page-quick-reference)

---

## 1. Understand Three Things First

### 1.1 This is a "server-authoritative" game

Game state, action legality, timers, and settlement are all decided by the **server**. Clients only display state and submit actions; they never secretly advance the game locally.

Therefore, online mode requires someone to provide a server first:

- An Android phone can act as both **server + player client**;
- A PC can also host a room through the GUI's **Local** mode;
- Other players join as clients.

### 1.2 Android hotspot host architecture

```text
                    ┌─────────────────────────────┐
                    │        Phone A (host)       │
                    │                             │
                    │  Built-in server 0.0.0.0:7777
                    │  Local client 127.0.0.1     │
                    │  Hotspot address 192.168.43.1
                    └──────────────┬──────────────┘
                                   │ Wi-Fi hotspot
              ┌────────────────────┼────────────────────┐
              │                    │                    │
        ┌─────▼─────┐        ┌─────▼─────┐        ┌─────▼─────┐
        │ Phone B   │        │ Tablet C  │        │ PC D      │
        │ client    │        │ client    │        │ client    │
        └───────────┘        └───────────┘        └───────────┘
```

Key points:

- Phone A's **hotspot IP** is for other devices, not `127.0.0.1`;
- `127.0.0.1` is only for Phone A to connect to its own local server;
- Other devices must connect to Phone A's hotspot, then enter the `IP:port` shown on Phone A;
- Everyone also needs the same **4-digit numeric room code**.

### 1.3 Minimum requirements to start online

- **The host is automatically seated and ready after creating a room**;
- At least 2 human players are ready (including the host);
- The host is seated and in the ready state;
- After the host clicks **Start game**, members who are not ready, not seated, or disconnected are removed from the room;
- Bots can fill empty seats after the game starts, but **bots cannot replace the second human player**.

> If you are alone, use **Offline** mode against bots instead of creating an online room.

---

## 2. Android Installation

### 2.1 Device requirements

- Android 8.0 (API 26) or later;
- arm64 device;
- Vulkan graphics support;
- 3 GB or more RAM recommended.

The v1.2.0 Android package is **arm64-v8a** and does not support 32-bit devices.

### 2.2 Download

Download from GitHub Releases:

```text
Bot-or-Fold-1.2.0-Android-arm64-v8a.apk
```

Release page:

```text
https://github.com/Fallflower/Bot_or_Fold/releases
```

The same release page provides `SHA256SUMS.txt` so you can verify the APK on a computer.

### 2.3 Install

1. Transfer the APK to your phone (USB cable, cloud drive, chat app, etc.);
2. Tap the APK in a file manager;
3. If the system says installing unknown apps is blocked, allow your file manager to install apps in Settings;
4. If "Play Protect" reports an unrecognized app, confirm the file came from the official Release above before continuing;
5. Open **Bot or Fold** after installation.

If you previously installed a test build with a different signature, you may see "App not installed" or a signature conflict. Uninstall the old version before installing v1.2.0.

### 2.4 First launch

- The top of the setup screen has `Language / 语言`, offering `English` or `中文`;
- On first launch the interface follows the system language by default;
- Your selection is saved and restored automatically on the next launch.

---

## 3. Android Hotspot Host: From Zero to a Game

This section covers the complete "Phone A opens a hotspot, starts the server, creates a room, and others join" workflow.

### 3.1 Preparation

Recommended before starting:

- Charge the phone, ideally while plugged in;
- Turn off VPN (both host and guests);
- Disable battery saver, or add Bot or Fold to the battery optimization allowlist;
- Keep the phone screen on and avoid clearing background apps during the game;
- Confirm the phone supports "Personal hotspot / Wi-Fi hotspot".

Running hotspot + server + screen together consumes significant battery and generates heat; this is normal.

### 3.2 Turn on the phone hotspot

Paths vary by brand; common examples:

```text
Settings → Network & internet → Hotspot & tethering → Wi-Fi hotspot
```

or:

```text
Settings → Connections → Mobile Hotspot and Tethering → Mobile Hotspot
```

Steps:

1. Turn on **Wi-Fi hotspot**;
2. Set the hotspot name (SSID) and password;
3. If options like "Keep hotspot on" or "Turn off hotspot automatically" exist, choose to keep it on;
4. Have other players connect to this hotspot.

Notes:

- **No internet connection is required.** The hotspot is only used for the LAN;
- If the system warns "No internet connection", choose to stay connected;
- Some carriers or devices restrict hotspots; if the hotspot cannot be enabled, try another phone or a regular Wi-Fi router;
- If using a router, make sure "AP isolation / Client isolation" is off.

### 3.3 Create a room on the host phone

Open Bot or Fold and go to the setup screen:

1. **Language / 语言**: choose 中文 or English;
2. **Play mode**: select **Online**;
3. **Player name**: enter your name, for example `Alice`;
4. **Server**: select **Local**;
5. **Room action**: select **Create room**;
6. **Address**: displays "Created locally"; no input needed;
7. **Seats**: choose 2–9;
8. **Bots**: choose **No bots** or **Fill seats**;
9. **Game mode**: **Standard** or **Short Deck**;
10. **Starting chips**: set each player's starting stack;
11. Tap **Create local room**.

After the room is created, the app will:

- Start the server inside the current process;
- Listen on `0.0.0.0:7777`;
- Automatically pick another free port if 7777 is in use;
- Join the local client through `127.0.0.1`;
- Open the room screen.

### 3.4 Find the address and room code to share

The room screen displays something like:

```text
Host 192.168.43.1:7777
Room 4821
```

You need to share **two things** with other players:

```text
Server: 192.168.43.1:7777
Room code: 4821
```

Notes:

- `192.168.43.1` is a common Android hotspot gateway address, but other phones may use `192.168.232.1`, `10.x.x.x`, or `172.x.x.x`;
- **Use the address actually shown by the app**;
- If multiple addresses are displayed (comma-separated), pick the one guests can reach on their network;
- If the port is not 7777, 7777 was occupied and the app fell back to a temporary port; **guests must enter the full port shown by the app**;
- Do not give `127.0.0.1` to other devices; it points to the guest itself.

> The port and address stay stable after the room is created; they may change after leaving the room or restarting the hotspot.

### 3.5 Host is automatically seated and ready

After creating a room, the host is **automatically seated in the first empty seat** and is **ready** immediately.

The host can:

- Tap **Unready** to leave the ready state temporarily;
- Tap **Stand** to leave the seat;
- Sit and ready again.

However, the game cannot start while the host is not seated or not ready.

### 3.6 Other players join

Each guest follows these steps.

#### Step 1: Connect to the hotspot

On the guest's phone/tablet/PC, connect to the host phone's hotspot and enter the hotspot password.

#### Step 2: Open Bot or Fold

Android guests install the same APK; desktop guests use the installer for their platform.

#### Step 3: Enter online settings

1. **Play mode**: **Online**;
2. **Player name**: enter your name;
3. **Server**: **Remote**;
4. **Address**: enter the full address shown by the host, for example `192.168.43.1:7777`;
5. **Room action**: **Join room**;
6. **Room code**: enter the 4-digit code, for example `4821`;
7. Tap **Join room**.

Address format requirements:

```text
Valid:   192.168.43.1:7777
Valid:   192.168.43.1          (port defaults to 7777 when omitted)
Invalid: http://192.168.43.1:7777
Invalid: 192.168.43.1 : 7777   (do not add spaces)
Invalid: 127.0.0.1:7777        (not for cross-device guests; only same-device local joins)
```

#### Step 4: Sit and ready up

1. Tap an empty seat at the room table;
2. Tap **Ready**;
3. Wait for the host to start.

If a hand is already in progress, you usually need to wait for it to settle before sitting in; join the room first and wait for the host to start the next hand.

### 3.7 Start the game

When the following conditions are met, the host's **Start game** button becomes enabled:

- The host is seated and ready;
- At least 2 human players are ready;
- Every participating human has at least a big blind in chips.

After the host taps **Start game**:

- Members who are not ready, not seated, or disconnected are immediately removed from the room and do not join the table;
- Players sitting out while waiting to rebuy remain in the room but do not join the current hand;
- If **Bots: Fill seats** is set, the server fills remaining empty seats with bots;
- If **Bots: No bots** is set, empty seats stay empty;
- The game starts the first hand.

> Again: **bots do not count toward the "at least 2 human players" requirement**. With only the host + bots, the Start button is not enabled.

### 3.8 Playing a hand

After a hand ends:

- The result is displayed on the table;
- The host can tap **Next hand**;
- Other players wait for the host to start the next hand;
- You can tap **View table** to return to the table view;
- If you do not want to play for a while, **Stand**; later return to the game with **Re-buy**;
- Tap **Leave** to leave the room.

### 3.9 Impact of the host leaving

If the host leaves the room, taps **Back to setup**, or closes the app, the built-in server stops:

- All guests are disconnected;
- The room code becomes invalid;
- You need to create a new room and share the new address and room code.

Therefore, during the game keep the host phone:

- With the app in the foreground;
- With the screen on;
- With the hotspot enabled;
- Without clearing background apps.

---

## 4. Settings Reference

### 4.1 Online settings

| Setting | Description |
|---|---|
| Play mode | `Offline` plays against bots; `Online` is LAN multiplayer |
| Player name | Name shown to other players; displays "Player" when left blank |
| Server | `Local` uses a server on this device; `Remote` connects to another device or a standalone server |
| Address | `Local + Create` shows "Created locally"; `Local + Join` and `Remote` take `IP:port` |
| Room action | `Create room` creates a room; `Join room` joins one |
| Room code | The 4-digit code shared by the host when joining |
| Seats | 2–9; maximum number of players the room can hold |
| Bots | `No bots` leaves seats empty; `Fill seats` fills empty seats at game start |
| Game mode | `Standard` 52-card deck; `Short Deck` 36-card deck (6–A) |
| Starting chips | Each player's starting stack, range 50–5000 |

### 4.2 Choosing Local vs Remote

| Scenario | Server | Room action |
|---|---|---|
| Using your own phone hotspot to host | Local | Create room |
| Hosting on a PC GUI | Local | Create room |
| Joining an existing local server on the same device | Local | Join room (address `127.0.0.1:<actual-port>`) |
| Joining another device's existing room | Remote | Join room |
| Creating a room on someone else's server | Remote | Create room |

Ordinary cross-device players joining an existing room should choose **Remote + Join room**.

If a local host is already running on the same device, use **Local + Join room** to reuse that server; do not start a second server.

---

## 5. Room Screen Reference

The room screen mainly contains:

- **Room code**: for example "Room 4821";
- **Host address**: local hosts show "Host IP:port";
- **Seats**: each seat shows the player name, chips, and host/bot/online/offline status;
- **Ready state**: Ready / Not ready;
- **Action buttons**: Ready, Unready, Stand, Re-buy, Start game, Next hand, View table, Leave.

Common seat markers:

| Marker | Meaning |
|---|---|
| Owner | The player who created the room |
| Bot | A bot filling a seat for the server |
| Online | Human client connected |
| Offline | Human client disconnected |
| Ready | Ready has been selected |
| Not ready | Not yet ready |
| Sitting out | Temporarily not participating in hands |

Readying and seat changes have short cooldowns:

- About 1 second after readying before you can unready;
- About 2 seconds after unreadying before you can ready again;
- About 1 second after sitting/changing seats before changing seats again.

A temporarily disabled button is not necessarily a bug; wait a second or two and try again.

---

## 6. Table Controls

When it is your turn, the action bar appears at the bottom:

- **Fold**;
- **Check** or **Call**;
- **Raise** or **All-in**.

On Android you can:

- Tap the raise button to use the current raise amount;
- **Swipe up/down with two fingers** to adjust the raise amount;
- When chips are insufficient or rules disallow raising, the button shows "Raise unavailable".

Common reasons for "Raise unavailable":

- You already acted and do not have the right to raise again in this round;
- Someone went all-in for a short stack that did not reach a full raise, so raising was not reopened;
- Your current chips are insufficient, so you can only call or go all-in.

This is part of Texas Hold'em rules and is not necessarily a bug.

Actions have a countdown (about 30 seconds by default); on timeout the server handles the action automatically according to the rules. Watch the countdown on the table.

---

## 7. Other Devices Joining

### 7.1 Windows

1. Download and unzip `Bot-or-Fold-1.2.0-Windows-x86_64.zip`;
2. Run `Bot or Fold.exe`;
3. If SmartScreen appears on first run, choose "More info → Run anyway";
4. Go to "Online → Remote" and enter the host address and room code.

To host from a Windows PC:

- Select "Online → Local";
- Create a room;
- Choose "Allow access" in the firewall prompt, at least for private networks;
- Other devices use the PC's LAN IP, not `127.0.0.1`.

### 7.2 Linux

1. Download the AppImage;
2. Run:

```bash
chmod +x Bot-or-Fold-1.2.0-Linux-x86_64.AppImage
./Bot-or-Fold-1.2.0-Linux-x86_64.AppImage
```

If FUSE is missing, install `libfuse2`, or use:

```bash
./Bot-or-Fold-1.2.0-Linux-x86_64.AppImage --appimage-extract-and-run
```

The steps to join or create a room are the same as Windows.

### 7.3 macOS (Apple Silicon)

> The macOS arm64 DMG is an optional artifact: it is included with the Release when the GitHub-hosted macOS runner is available and the build succeeds; if this Release does not include it, Apple Silicon users can build and run from source as described in the README. The following installation steps apply when a DMG is provided.

1. Download `Bot-or-Fold-1.2.0-macOS-arm64.dmg`;
2. Open the DMG and drag the app into Applications;
3. If Gatekeeper blocks the first launch, right-click the app and choose Open, or allow it in "System Settings → Privacy & Security";
4. The steps to join or create a room are the same as Windows.

v1.2.0 only provides an **Apple Silicon (M series) arm64** package and does not support Intel Macs. The app is not notarized by Apple.

### 7.4 Desktop GUI as host

The desktop build can also host a room directly:

1. Online;
2. Set Server to Local;
3. Configure seats, bots, deck mode, and chips;
4. Create local room;
5. Share the `IP:port` and 4-digit room code shown in the UI with other devices on the LAN.

If port 7777 is in use, the UI shows the actual port; the firewall must allow that TCP port.

### 7.5 Joining a local room on the same device (since v1.0.1)

If a local host is already running on the same device, you can start another client to join it **without starting another server**:

1. The host has already created a room with `Local + Create room`;
2. In the second client, set `Server: Local`;
3. Set `Room action: Join room`;
4. Set `Address` to `127.0.0.1:<actual-port>` (default `127.0.0.1:7777`; if the host used a fallback port, enter the actual port);
5. Enter the host's 4-digit room code and join.

This workflow is mainly for running multiple clients on one PC during integration testing. Normal phone-hotspot guests still use `Remote + Join room` with the host's LAN hotspot address.

### 7.6 CLI (build from source)

Official release packages do not include the terminal client. If you built `holdem_cli` from source, you can join an Android host:

```bash
./holdem_cli --connect 192.168.43.1:7777 --room 4821 --name Alice
```

Chinese interface:

```bash
./holdem_cli --connect 192.168.43.1:7777 --room 4821 --name XiaoMing --lang zh
```

The CLI can also connect to a desktop GUI's local server or a separately launched `holdem_server`.

---

## 8. Troubleshooting

### 8.1 Guest cannot connect to the host

Check in order:

1. Is the guest connected to the **host phone's hotspot**, rather than its own mobile data or another Wi-Fi?
2. Is the address the one shown in the host UI, rather than `127.0.0.1`?
3. Is the port complete, especially a temporary port after 7777 was occupied?
4. Is the room code a 4-digit number matching the host?
5. Is the host still on the room screen, without accidentally tapping "Back to setup" or "Leave"?
6. Are both host and guest VPNs off?
7. If using a router, is "AP isolation / Client isolation" enabled?
8. Is the desktop host blocked by the firewall, and is the corresponding TCP port allowed?

### 8.2 "Server address must be host or host:port"

Enter only `IP` or `IP:port` in the address field:

```text
192.168.43.1:7777
```

Do not include `http://`, and do not add spaces around the colon.

### 8.3 Room does not exist / incorrect room code

- Room codes are 4 digits; enter the one shown by the host;
- Confirm you are connecting to the same server address;
- The host may have exited or restarted the room, requiring a new address and room code;
- If the host restarted the hotspot, the IP may have changed.

### 8.4 The "Start game" button is grayed out

Check:

- Are there at least **2 ready human players**?
- Is the host seated and ready (the host is seated and ready automatically after creating a room, but may have manually unreadyed)?
- Is anyone in "sitting out" status?
- Do the humans have enough chips for the big blind?

Members who are not ready or not seated do not block startup, but they are removed from the room after the host clicks "Start game".

Bots do not count as a second human. With only the host + bots, an online game cannot start.

### 8.5 I'm alone and want to play bots

Use offline mode:

1. Select Play mode **Offline**;
2. Set player count, position, deck mode, and chips;
3. Tap Start.

Offline mode does not need a hotspot, server, or room code.

### 8.6 Android hotspot turns off automatically / server disconnects

- Plug in the charger;
- Keep the app in the foreground;
- Disable battery saver;
- Add the app to the battery optimization allowlist;
- Check whether the system has "turn off hotspot when no devices connect";
- Some carriers restrict hotspots; try another phone or a router.

### 8.7 Guest disconnects

- The client automatically attempts to reconnect;
- If it returns to the setup screen, try "Resume saved session";
- The reconnect window is about 1 minute;
- If the host has left, the room is closed and cannot be restored.

### 8.8 Android installation fails

- Confirm Android 8.0 or later;
- Confirm the device is arm64;
- Allow "Install unknown apps";
- Uninstall an older signed version before reinstalling;
- Download the APK again and verify with `SHA256SUMS.txt`.

### 8.9 Android exits immediately after opening

v1.2.0 requires Vulkan. Some low-end devices only have OpenGL ES and may not be able to run it. Use a phone or tablet that supports Vulkan.

### 8.10 macOS cannot open the app

- Confirm it is Apple Silicon (M series); v1.2.0 does not provide an Intel package;
- Right-click the app and choose Open;
- Or choose "Open Anyway" in "System Settings → Privacy & Security";
- The app is not notarized; this is expected.

### 8.11 Lag / overheating

- The host phone runs the server, client, and bots simultaneously, which is demanding on low-end devices;
- Reduce the number of seats and bots;
- Use a 5 GHz hotspot if supported;
- Keep devices close together and avoid simultaneous downloads/video playback;
- Keep the phone plugged in and out of direct sunlight.

---

## 9. Network and Security

- The current version targets **LAN**; it does not include a public lobby, NAT traversal, or TLS encryption;
- Do not expose port 7777 directly to the public internet;
- The 4-digit room code is only for convenience, **not a security credential**;
- Use a hotspot password and invite only trusted people;
- Do not host an unsecured room on public Wi-Fi;
- The game uses virtual chips and does not involve real money.

For cross-region play, use a trusted VPN / virtual LAN tool at your own risk and responsibility for security configuration.

---

## 10. Offline Practice

Offline mode is suitable for:

- Learning the rules alone;
- Testing bot strategy;
- Playing a few quick hands without opening a hotspot.

Steps:

1. Select Play mode **Offline**;
2. Set the number of players;
3. Set your position;
4. Choose Standard or Short Deck;
5. Set starting chips;
6. Tap Start.

Offline mode has no room code, address, or ready flow.

---

## 11. FAQ

**Q: Do I need internet access?**
No. A LAN / hotspot is enough; you can play even when the phone has no mobile data.

**Q: Can the host also play?**
Yes. After creating a room, the host is automatically seated and ready and joins the game directly; the host can also unready or stand.

**Q: What is the maximum number of players?**
2–9 players.

**Q: Can bots replace the second human?**
No. Online games require at least 2 human players; bots only fill empty seats.

**Q: Can one person create an online room and play against bots?**
Use offline mode instead.

**Q: Can Android, Windows, macOS, and Linux play together?**
Yes, they use the same protocol; using v1.2.0 on all devices is recommended.

**Q: Is the room code secure?**
No, it is only 4 digits. Use a hotspot password and a trusted network.

**Q: What happens when the host leaves?**
The local server stops, the room closes, and all guests are disconnected.

**Q: Why is the port not 7777?**
When 7777 is in use, the app automatically falls back to a temporary port; always use the port shown in the UI.

**Q: Can I use an Intel Mac?**
v1.2.0 only provides an Apple Silicon arm64 package.

**Q: Can I play over the public internet?**
The current version does not provide a public lobby, NAT traversal, or TLS.

---

## 12. One-Page Quick Reference

### Host (Android hotspot)

```text
1. Turn on the phone's Wi-Fi hotspot and set a password
2. Open Bot or Fold
3. Online
4. Server: Local
5. Enter player name, seats, bots, deck mode, starting chips
6. Create local room
7. Note: Host IP:port + 4-digit room code
8. Host is automatically seated and ready; you can unready or stand
9. Wait for at least 2 humans to ready → Start game
10. During the game keep the app in the foreground, screen on, hotspot on
```

### Guest

```text
1. Connect to the host phone's hotspot
2. Open Bot or Fold
3. Online
4. Server: Remote
5. Address: IP:port shown by the host
6. Room action: Join room
7. Enter the 4-digit room code
8. Join → tap an empty seat → Ready
9. Wait for the host to start
```

### Share template

```text
Bot or Fold room
Server: 192.168.43.1:7777
Room code: 4821
```

Replace the IP, port, and room code above with what your UI actually shows.

---

If you encounter an issue not covered by this guide, include the following in a GitHub Issue:

- Platform and version (for example Android 14 / v1.2.0);
- Whether you are the host or a guest;
- The address, port, and error message shown in the UI;
- Steps to reproduce.

Project URL:

```text
https://github.com/Fallflower/Bot_or_fold
```

Original code is licensed under AGPL-3.0-only; third-party components retain their respective licenses. See `LICENSE` and `THIRD_PARTY_NOTICES.md` in the repository for full texts.
