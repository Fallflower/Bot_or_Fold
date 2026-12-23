# Bot or Fold Android

This directory owns the Android application packaging for Holdem. EUI-NEO's Android
branch supplies SDL2/Vulkan runtime integration, while the application ID, assets,
resources, launcher icon, and native app source are owned by this repository.

## Fixed toolchain

- Android SDK Platform 36
- Android NDK `27.0.12077973`
- CMake `3.22.1`
- SDL2 `2.32.10`
- ABI `arm64-v8a`
- Minimum Android API 26
- Vulkan-capable phone

The EUI-NEO submodule must be checked out at Android commit
`36148c066e8eb5e997b4bf80910c4a38afe8f1b5`.

## Build

Install Android Studio with the toolchain above, then run from the repository root:

```powershell
.\Android\scripts\build-apk.ps1
```

If Gradle or SDL2 must be downloaded through a local HTTP proxy:

```powershell
.\Android\scripts\build-apk.ps1 -Proxy http://127.0.0.1:9090
```

The debug APK is written to:

```text
Android/app/build/outputs/apk/debug/app-debug.apk
```

For a distributable build, run:

```bash
./Android/scripts/build-apk.sh --task :app:assembleRelease
```

The release APK is written to `Android/app/build/outputs/apk/release/app-release.apk`.
Its `versionName` defaults to the repository root `VERSION` file; `versionCode` is
derived from that version (`1.0.0` → `10000`). `--version-name` and `--version-code`
can still override both values. The release build currently uses the debug signing
configuration so it can be sideloaded; replace it with a private keystore before
publishing to an app store.

### Linux 构建

Linux 无需安装 Android Studio，可使用命令行 SDK/Gradle 构建。本机已验证的工具链：

- JDK 21（`JAVA_HOME`）
- Gradle `9.9.4`（推荐；也可通过 `GRADLE_BIN` 指定。EUI-NEO wrapper 固定为旧版 9.4.1，仅作兜底）
- Android SDK Platform 36、Build-Tools 36.0.0
- Android NDK `27.0.12077973`
- CMake `3.22.1`
- SDL2 `2.32.10`，默认缓存到 `Android/.deps/SDL2-2.32.10`

SDK 组件可通过 `sdkmanager` 安装：

```bash
sdkmanager "platform-tools" "platforms;android-36" \
    "build-tools;36.0.0" "ndk;27.0.12077973" "cmake;3.22.1"
```

在仓库根目录运行：

```bash
./Android/scripts/build-apk.sh
```

脚本会按以下顺序查找工具：

- JDK：`JAVA_HOME`、`~/.local/opt/jdk-21`、Android Studio 的 JBR
- Android SDK：`ANDROID_HOME`、`ANDROID_SDK_ROOT`、`~/Android/Sdk`
- Gradle：`GRADLE_BIN`、`~/.local/opt/gradle-9.9.4`、`~/.local/opt/gradle-9.4.1`、系统 `gradle`、EUI-NEO wrapper

可通过参数覆盖：

```bash
./Android/scripts/build-apk.sh \
    --sdl2-dir /path/to/SDL2-2.32.10 \
    --task :app:assembleRelease \
    --proxy http://127.0.0.1:9090
```

`--proxy` 只应在网络确实无法直连时使用；脚本仅把代理参数传给 Gradle JVM。

Android 目标通过 `holdem_client` 链接在线模式的 `RemoteSession`；不要只链接
`holdem_core`，否则原生库会在链接阶段缺少 client 符号。

## 界面语言

GNU/Linux、Windows、macOS 与 Android 的设置页顶部都有 `Language / 语言` 切换：

- 首次启动自动跟随系统语言（中文系统显示中文，其他系统显示英文）；
- `English` / `中文` 可随时切换；
- 选择会保存到运行目录的 `holdem_settings.txt`，下次启动自动恢复。

CLI 使用 `--lang auto|en|zh` 选择语言；未指定时同样跟随 `LANG`/`LC_ALL` 等系统设置。

## 局域网热点宿主

Android 版本内置权威服务器，不需要另开电脑或服务器进程：

1. 打开手机热点，让附近设备连接该热点。
2. 在游戏中进入 `在线`，把 `服务器` 选择为 `本地`。
3. 设置座位、机器人、模式和筹码后，点击 `创建本地房间`。
4. 应用会在当前进程内启动 server，本机客户端通过 `127.0.0.1` 加入；
   房间桌面会显示 `Host <IP>:<端口>` 和 4 位数字房间码。
5. 其他玩家选择 `在线`，把 `服务器` 选择为 `远程`，填写上面的
   `IP:端口`，选择 `加入房间` 并输入 4 位数字房间码。

实现约束：

- Server 监听 `0.0.0.0:7777`；端口被占用时自动回退到临时端口，UI 显示实际端口。
- 服务器复用已有 `holdem_server_lib`，最多 16 个 TCP 连接、4 个房间。
- 热点 IP 从 Android 的 `getifaddrs` 读取，`ap0`/`swlan0` 等热点接口优先显示。
- Android 仅需 `INTERNET` 权限；不依赖 `ACCESS_WIFI_STATE` 或定位权限。
- 宿主期间应用保持前台并保持屏幕常亮。返回设置页或离开房间会关闭本地 server。
- 本机宿主会话不会写入 `holdem_session.txt`，避免下次启动恢复一个已失效的回环房间。


The Android target builds the real Holdem setup page, game core, and table GUI. The
setup page follows the user's device orientation and switches between its
single-column and two-column layouts using the actual SDL viewport. Starting a game
switches to a fixed landscape orientation; returning to table setup restores
`fullUser` orientation.
The activity also closes the soft keyboard before changing orientation so the IME
and SDL surface do not compete to resize the drawable during the transition. Holdem
overrides SDL's Android orientation hook so its resizable native window cannot
replace this page-specific policy. The manifest identifies the app as a game so
Android 16 applies its documented game exception for orientation restrictions.

The Android build compiles a generated copy of EUI-NEO with compositor-managed
Vulkan rotation. The pinned EUI backend advertises `currentTransform` without doing
the matching projection, viewport, and scissor pre-rotation; delegating rotation to
Android prevents the rendered surface and SDL input coordinates from diverging.
During a viewport change, the generated SDL loop also keeps requesting full frames
until the drawable size is stable, allowing Vulkan swapchain recreation and the
responsive setup form to settle without requiring a touch event.

The two hand-ranking tables remain external files. `resources/*.bin` is copied into
the APK assets, and the activity copies the asset tree into its internal files
directory before SDL starts. The shared resource locator then loads the same
`resources/card5_dic_zipped.bin` or `resources/card5_dic_zipped_shortdeck.bin`
path on Android and desktop; no generated ranker C++ source is embedded in the APK.
