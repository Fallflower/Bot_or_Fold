#!/usr/bin/env bash
# 在 Linux 上构建 Bot or Fold 的 Android APK。
#
# 与 build-apk.ps1 使用同一套 Gradle 工程，区别只在于工具链定位方式：
# - 优先使用 JAVA_HOME 或 ~/.local/opt/jdk-21 中的 JDK；
# - 优先使用本地 Gradle 发行版，避免从 GitHub 下载 wrapper 分发包；
# - Android SDK 默认读取 ANDROID_HOME/ANDROID_SDK_ROOT 或 ~/Android/Sdk。

set -euo pipefail

ANDROID_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PROJECT_ROOT="$(cd "${ANDROID_ROOT}/.." && pwd)"

TASK=":app:assembleDebug"
SDL2_DIR="${SDL2_DIR:-}"
PROXY="${HTTPS_PROXY:-${https_proxy:-}}"
VERSION_NAME=""
VERSION_CODE="0"

usage() {
    cat <<'EOF'
用法: Android/scripts/build-apk.sh [选项]

选项:
  -s, --sdl2-dir DIR        SDL2 源码目录（默认 Android/.deps/SDL2-2.32.10）
  -t, --task TASK           Gradle 任务（默认 :app:assembleDebug）
  -p, --proxy URL           可选 HTTP 代理，例如 http://127.0.0.1:9090
      --version-name NAME   覆盖 versionName
      --version-code CODE   覆盖 versionCode
  -h, --help                显示本帮助
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        -s|--sdl2-dir)
            SDL2_DIR="$2"
            shift 2
            ;;
        -t|--task)
            TASK="$2"
            shift 2
            ;;
        -p|--proxy)
            PROXY="$2"
            shift 2
            ;;
        --version-name)
            VERSION_NAME="$2"
            shift 2
            ;;
        --version-code)
            VERSION_CODE="$2"
            shift 2
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "未知参数: $1" >&2
            usage >&2
            exit 2
            ;;
    esac
done

find_java_home() {
    local candidate
    for candidate in \
        "${JAVA_HOME:-}" \
        "${HOME}/.local/opt/jdk-21" \
        "/opt/android-studio/jbr" \
        "${HOME}/android-studio/jbr" \
        "${HOME}/.local/share/JetBrains/Toolbox/apps/AndroidStudio/jbr"; do
        if [[ -n "${candidate}" && -x "${candidate}/bin/java" ]]; then
            printf '%s\n' "${candidate}"
            return 0
        fi
    done
    return 1
}

find_android_sdk() {
    local candidate
    for candidate in \
        "${ANDROID_HOME:-}" \
        "${ANDROID_SDK_ROOT:-}" \
        "${HOME}/Android/Sdk" \
        "${HOME}/android-sdk"; do
        if [[ -n "${candidate}" && -d "${candidate}/platforms" ]]; then
            printf '%s\n' "${candidate}"
            return 0
        fi
    done
    return 1
}

find_gradle() {
    local candidate
    if [[ -n "${GRADLE_BIN:-}" && -x "${GRADLE_BIN}" ]]; then
        printf '%s\n' "${GRADLE_BIN}"
        return 0
    fi
    for candidate in \
        "${HOME}/.local/opt/gradle-9.9.4/bin/gradle" \
        "${HOME}/.local/opt/gradle-9.4.1/bin/gradle" \
        "/opt/gradle/bin/gradle"; do
        if [[ -x "${candidate}" ]]; then
            printf '%s\n' "${candidate}"
            return 0
        fi
    done
    if command -v gradle >/dev/null 2>&1; then
        command -v gradle
        return 0
    fi
    if [[ -x "${PROJECT_ROOT}/external/EUI-NEO/Android/gradlew" ]]; then
        printf '%s\n' "${PROJECT_ROOT}/external/EUI-NEO/Android/gradlew"
        return 0
    fi
    return 1
}

JAVA_HOME="$(find_java_home)" || {
    echo "未找到 JDK 21。请设置 JAVA_HOME，或安装到 ~/.local/opt/jdk-21。" >&2
    exit 1
}
ANDROID_HOME="$(find_android_sdk)" || {
    echo "未找到 Android SDK。请设置 ANDROID_HOME/ANDROID_SDK_ROOT。" >&2
    exit 1
}
GRADLE="$(find_gradle)" || {
    echo "未找到 Gradle。请设置 GRADLE_BIN，或安装到 ~/.local/opt/gradle-9.9.4。" >&2
    exit 1
}

if [[ -z "${SDL2_DIR}" && -d "${ANDROID_ROOT}/.deps/SDL2-2.32.10" ]]; then
    SDL2_DIR="${ANDROID_ROOT}/.deps/SDL2-2.32.10"
fi
if [[ -n "${SDL2_DIR}" && ! -f "${SDL2_DIR}/CMakeLists.txt" ]]; then
    echo "SDL2 目录无效: ${SDL2_DIR}" >&2
    exit 1
fi

export JAVA_HOME
export ANDROID_HOME
export ANDROID_SDK_ROOT="${ANDROID_HOME}"

GRADLE_ARGS=("-p" "${ANDROID_ROOT}" "${TASK}")
if [[ -n "${SDL2_DIR}" ]]; then
    GRADLE_ARGS+=("-Psdl2Dir=${SDL2_DIR}")
fi
if [[ -n "${VERSION_NAME}" ]]; then
    GRADLE_ARGS+=("-PholdemVersion=${VERSION_NAME}")
fi
if [[ "${VERSION_CODE}" -gt 0 ]]; then
    GRADLE_ARGS+=("-PholdemVersionCode=${VERSION_CODE}")
fi

# 参考 build-apk.ps1：仅在用户显式传入代理时设置 Gradle JVM 代理参数。
PREVIOUS_GRADLE_OPTS="${GRADLE_OPTS:-}"
cleanup() {
    if [[ "${GRADLE_OPTS:-}" != "${PREVIOUS_GRADLE_OPTS}" ]]; then
        export GRADLE_OPTS="${PREVIOUS_GRADLE_OPTS}"
    fi
}
trap cleanup EXIT

if [[ -n "${PROXY}" ]]; then
    proxy_host_port="${PROXY#*://}"
    proxy_host="${proxy_host_port%%:*}"
    proxy_port="${proxy_host_port##*:}"
    if [[ -z "${proxy_host}" || -z "${proxy_port}" || "${proxy_port}" == "${proxy_host_port}" ]]; then
        echo "代理地址必须包含主机和端口，例如 http://127.0.0.1:9090。" >&2
        exit 1
    fi
    GRADLE_OPTS="${PREVIOUS_GRADLE_OPTS} -Dhttp.proxyHost=${proxy_host} -Dhttp.proxyPort=${proxy_port} -Dhttps.proxyHost=${proxy_host} -Dhttps.proxyPort=${proxy_port}"
    export GRADLE_OPTS
fi

# 强制使用已安装的 JDK，避免 Gradle 在无外网环境尝试自动下载工具链。
export GRADLE_OPTS="${GRADLE_OPTS:-} -Dorg.gradle.java.installations.auto-download=false"

echo "JDK:     ${JAVA_HOME}"
echo "SDK:     ${ANDROID_HOME}"
echo "Gradle:  ${GRADLE}"
if [[ -n "${SDL2_DIR}" ]]; then
    echo "SDL2:    ${SDL2_DIR}"
fi
echo "Task:    ${TASK}"

"${GRADLE}" "${GRADLE_ARGS[@]}"

case "${TASK}" in
    *assembleDebug*)
        echo "APK: ${ANDROID_ROOT}/app/build/outputs/apk/debug/app-debug.apk"
        ;;
    *assembleRelease*)
        echo "APK: ${ANDROID_ROOT}/app/build/outputs/apk/release/app-release.apk"
        ;;
esac
