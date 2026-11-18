#!/usr/bin/env bash
# 一条命令启动：1 个服务端 + 3 个 GUI 客户端 + 1 个 CLI 客户端。
# 服务端和 GUI 的日志保存在临时目录；Ctrl+C 会统一关闭本次启动的进程。

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT_DIR/build"
HOST="127.0.0.1"
PORT="7777"
GUI_NAMES=("Alice" "Bob" "Carol")
CLI_NAME="Dave"
OPEN_TERMINAL=1

usage() {
    cat <<'EOF'
用法：
  scripts/run_local_match.sh [选项]

选项：
  --build-dir DIR   构建目录（默认 <项目>/build）
  --host HOST       服务器地址（默认 127.0.0.1）
  --port PORT       TCP 端口（默认 7777）
  --gui-names NAMES 逗号分隔的三个 GUI 玩家名
  --cli-name NAME   CLI 玩家名（默认 Dave）
  --no-terminal     不打开新终端，CLI 直接在当前终端运行
  --help            显示本帮助

启动后：
  - 三个 GUI 的设置页已预填 Online、服务器地址和玩家名；
  - 任选一个客户端创建房间，其余客户端用房号加入；
  - GUI 的会话文件分别保存在本次运行的临时目录，不会互相覆盖。
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        --host) HOST="$2"; shift 2 ;;
        --port) PORT="$2"; shift 2 ;;
        --gui-names)
            IFS=',' read -r -a GUI_NAMES <<< "$2"
            shift 2
            ;;
        --cli-name) CLI_NAME="$2"; shift 2 ;;
        --no-terminal) OPEN_TERMINAL=0; shift ;;
        --help|-h) usage; exit 0 ;;
        *) echo "未知选项：$1" >&2; usage >&2; exit 2 ;;
    esac
done

if [[ ${#GUI_NAMES[@]} -ne 3 ]]; then
    echo "需要恰好 3 个 GUI 玩家名，逗号分隔" >&2
    exit 2
fi

if [[ ! -d "$BUILD_DIR" ]]; then
    echo "构建目录不存在：$BUILD_DIR" >&2
    exit 1
fi
GUI_BIN="$BUILD_DIR/holdem_gui"
if [[ ! -x "$GUI_BIN" && -x "$BUILD_DIR/bot-or-fold" ]]; then
    GUI_BIN="$BUILD_DIR/bot-or-fold"
fi
if [[ ! -x "$BUILD_DIR/holdem_server" || ! -x "$GUI_BIN" \
   || ! -x "$BUILD_DIR/holdem_cli" ]]; then
    echo "构建目录缺少 holdem_server/holdem_gui/holdem_cli：$BUILD_DIR" >&2
    echo "请先: cmake --build \"$BUILD_DIR\" -j\"\$(nproc)\"" >&2
    exit 1
fi

port_is_listening() {
    if command -v ss >/dev/null 2>&1; then
        ss -ltn "sport = :$PORT" 2>/dev/null | grep -q LISTEN
        return
    fi
    if command -v nc >/dev/null 2>&1; then
        nc -z "$HOST" "$PORT" >/dev/null 2>&1
        return
    fi
    (exec 3<>"/dev/tcp/$HOST/$PORT") >/dev/null 2>&1
}

if port_is_listening; then
    echo "端口 $PORT 已被占用，请用 --port 指定其他端口" >&2
    exit 1
fi

RUN_DIR="$(mktemp -d "${TMPDIR:-/tmp}/bot-or-fold-demo.XXXXXX")"
SERVER_PID=""
GUI_PIDS=()
CLI_PID=""

cleanup() {
    trap - INT TERM EXIT
    for pid in "${GUI_PIDS[@]:-}" "$CLI_PID" "$SERVER_PID"; do
        [[ -n "$pid" ]] && kill "$pid" 2>/dev/null || true
    done
    wait 2>/dev/null || true
    echo
    echo "已停止。日志目录：$RUN_DIR"
}
trap cleanup INT TERM EXIT

echo "启动服务端 $HOST:$PORT ..."
(
    cd "$BUILD_DIR"
    exec ./holdem_server \
        --bind "$HOST" --port "$PORT" \
        --resources resources \
        --action-timeout-ms 30000 \
        --next-hand-delay-ms 5000 \
        --bot-delay-ms 0 \
        --hand-history "$RUN_DIR/hand_history.jsonl" \
        --stats-interval-ms 10000
) >"$RUN_DIR/server.log" 2>&1 &
SERVER_PID=$!

ready=0
for _ in $(seq 1 100); do
    if ! kill -0 "$SERVER_PID" 2>/dev/null; then
        echo "服务端启动失败：" >&2
        tail -20 "$RUN_DIR/server.log" >&2 || true
        exit 1
    fi
    if port_is_listening; then
        ready=1
        break
    fi
    sleep 0.05
done
if [[ "$ready" -ne 1 ]]; then
    echo "等待服务端监听超时" >&2
    exit 1
fi

echo "启动 3 个 GUI 客户端 ..."
for i in 0 1 2; do
    name="${GUI_NAMES[$i]}"
    (
        cd "$BUILD_DIR"
        BOT_OR_FOLD_ONLINE=1 \
        BOT_OR_FOLD_SERVER="$HOST:$PORT" \
        BOT_OR_FOLD_NAME="$name" \
        HOLDEM_SESSION_FILE="$RUN_DIR/session-$name.txt" \
        exec "$GUI_BIN"
    ) >"$RUN_DIR/gui-$i.log" 2>&1 &
    GUI_PIDS+=("$!")
done

CLI_COMMAND="cd \"$BUILD_DIR\" && ./holdem_cli --connect \"$HOST:$PORT\" --name \"$CLI_NAME\""

echo
echo "服务端: $HOST:$PORT"
echo "GUI:    ${GUI_NAMES[0]}, ${GUI_NAMES[1]}, ${GUI_NAMES[2]}"
echo "CLI:    $CLI_NAME"
echo
echo "测试提示："
echo "  1. 在一个 GUI 中点击 Create online room，记下房号；"
echo "  2. 其他 GUI 选择 Join room 并输入房号；"
echo "  3. CLI 窗口中也可以创建/加入同一房间；"
echo "  4. 房主点击 Start game。"
echo
echo "日志: $RUN_DIR"
echo "Ctrl+C 结束本次测试。"
echo

if [[ "$OPEN_TERMINAL" -eq 1 ]] && command -v x-terminal-emulator >/dev/null 2>&1; then
    TERMINAL_BIN="$(readlink -f "$(command -v x-terminal-emulator)")"
    case "$(basename "$TERMINAL_BIN")" in
        ptyxis|gnome-terminal|kgx)
            "$TERMINAL_BIN" -- bash -lc "$CLI_COMMAND" >/dev/null 2>&1 &
            ;;
        *)
            "$TERMINAL_BIN" -e bash -lc "$CLI_COMMAND" >/dev/null 2>&1 &
            ;;
    esac
    CLI_PID=$!
else
    echo "CLI 运行在当前终端；退出 CLI 后本次测试结束。"
    echo
    # 让 CLI 接管当前终端；exit 后由 trap 清理其他进程。
    (cd "$BUILD_DIR" && exec ./holdem_cli --connect "$HOST:$PORT" --name "$CLI_NAME")
fi

# 没有前台 CLI 时（或 CLI 退出后）保持脚本存活，直到 Ctrl+C。
while kill -0 "$SERVER_PID" 2>/dev/null; do
    sleep 1
done
