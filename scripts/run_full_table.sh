#!/usr/bin/env bash
# 顺序启动九人联调：1 个服务器、5 个 GUI、4 个 CLI；首个 GUI 建房。
# 服务端和 GUI 的日志保存在临时目录；Ctrl+C 会统一关闭本次启动的进程。

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT_DIR/build"
HOST="127.0.0.1"
PORT="7777"
GUI_NAMES=("Alice" "Bob" "Carol" "Dave" "Eve")
CLI_NAMES=("Frank" "Grace" "Heidi" "Ivan")
SMOKE_TEST=0
OPEN_TERMINAL=1

usage() {
    cat <<'EOF'
用法：scripts/run_full_table.sh [选项]
  --build-dir DIR   构建目录（默认 <项目>/build）
  --host HOST       本机服务器监听及客户端连接地址（默认 127.0.0.1）
  --port PORT       TCP 端口（默认 7777）
  --gui-names NAMES 逗号分隔的五个 GUI 玩家名
  --cli-names NAMES 逗号分隔的四个 CLI 玩家名
  --no-terminal     CLI 在后台伪终端中运行，仅用于自动测试；日志保留
  --smoke-test      九人确认进入同一房间后退出，不启动牌局
  --help            显示帮助

第一个 GUI 自动创建九人房，其余客户端依次确认入房；不填充 Bot。
默认四个 CLI 各自打开终端。九人入房后手动入座、准备，由 GUI 房主开始。
设置、会话、入房确认、终端日志保存在独立临时目录；Ctrl+C 统一退出。
不自动操作牌局，便于自行布置测试和截图场景。需要 Python 3、util-linux script。
EOF
}

while [[ $# -gt 0 ]]; do
    if [[ "$1" != --help && "$1" != -h && "$1" != --no-terminal && "$1" != --smoke-test && $# -lt 2 ]]; then
        echo "选项缺少参数：$1" >&2; exit 2
    fi
    case "$1" in
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        --host) HOST="$2"; shift 2 ;;
        --port) PORT="$2"; shift 2 ;;
        --gui-names)
            IFS=',' read -r -a GUI_NAMES <<< "$2"
            shift 2
            ;;
        --cli-names) IFS=',' read -r -a CLI_NAMES <<< "$2"; shift 2 ;;
        --smoke-test) SMOKE_TEST=1; shift ;;
        --no-terminal) OPEN_TERMINAL=0; shift ;;
        --help|-h) usage; exit 0 ;;
        *) echo "未知选项：$1" >&2; usage >&2; exit 2 ;;
    esac
done

if [[ ${#GUI_NAMES[@]} -ne 5 || ${#CLI_NAMES[@]} -ne 4 ]]; then
    echo "需要恰好 5 个 GUI 名字、4 个 CLI 名字，逗号分隔" >&2
    exit 2
fi

if [[ ! "$PORT" =~ ^[0-9]{1,5}$ ]] || (( 10#$PORT < 1 || 10#$PORT > 65535 )); then
    echo "端口必须在 1～65535 之间" >&2; exit 2
fi
for name in "${GUI_NAMES[@]}" "${CLI_NAMES[@]}"; do
    [[ -n "$name" ]] || { echo "玩家名不能为空" >&2; exit 2; }
done
command -v python3 >/dev/null || { echo "需要 Python 3" >&2; exit 1; }
command -v script >/dev/null || { echo "需要 util-linux script" >&2; exit 1; }
if [[ "$OPEN_TERMINAL" -eq 1 ]] && ! command -v x-terminal-emulator >/dev/null; then
    echo "找不到 x-terminal-emulator；自动测试可用 --no-terminal" >&2; exit 1
fi
if [[ ! -d "$BUILD_DIR" ]]; then
    echo "构建目录不存在：$BUILD_DIR" >&2
    exit 1
fi
BUILD_DIR="$(cd "$BUILD_DIR" && pwd)"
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
    python3 - "$HOST" "$PORT" <<'PYPORT'
import socket, sys
try:
    with socket.create_connection((sys.argv[1], int(sys.argv[2])), timeout=0.2):
        pass
except OSError:
    sys.exit(1)
PYPORT
}

if port_is_listening; then
    echo "端口 $PORT 已被占用，请用 --port 指定其他端口" >&2
    exit 1
fi

RUN_DIR="$(mktemp -d "${TMPDIR:-/tmp}/bot-or-fold-demo.XXXXXX")"
SERVER_PID=""
GUI_PIDS=()
CLI_PIDS=()
TERMINAL_PIDS=()

cleanup() {
    trap - INT TERM EXIT
    # 终端可能由已有的桌面进程创建，必须按 CLI 自己的 PID 清理。
    for file in "$RUN_DIR"/cli-*.pid; do
        if [[ -f "$file" ]]; then
            read -r pid < "$file" || true
            [[ "${pid:-}" =~ ^[0-9]+$ ]] && kill "$pid" 2>/dev/null || true
        fi
    done
    for pid in "${GUI_PIDS[@]:-}" "${CLI_PIDS[@]:-}" "${TERMINAL_PIDS[@]:-}" "$SERVER_PID"; do
        [[ -n "$pid" ]] && kill "$pid" 2>/dev/null || true
    done
    wait 2>/dev/null || true
    echo
    echo "已停止。日志目录：$RUN_DIR"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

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

wait_for_room() {
    local marker="$1" pid="$2" pid_file="${3:-}"
    for ((attempt=0; attempt<600; attempt++)); do
        if [[ -s "$marker" ]]; then
            read -r code < "$marker"
            if [[ "$code" =~ ^[0-9]{4}$ ]] && { [[ -z "${ROOM_CODE:-}" ]] || [[ "$code" == "$ROOM_CODE" ]]; }; then
                return 0
            fi
            echo "入房确认无效或房号不一致：$marker" >&2; return 1
        fi
        if [[ -n "$pid_file" && -f "$pid_file" ]]; then
            read -r pid < "$pid_file" || true
        fi
        if ! kill -0 "$SERVER_PID" 2>/dev/null; then
            echo "服务器提前退出，见 $RUN_DIR/server.log" >&2; return 1
        fi
        if [[ -n "$pid" ]] && ! kill -0 "$pid" 2>/dev/null; then
            echo "客户端提前退出，见 $RUN_DIR" >&2; return 1
        fi
        sleep 0.1
    done
    echo "等待入房超时：$marker；见 $RUN_DIR" >&2; return 1
}

ROOM_CODE=""
for i in 0 1 2 3 4; do
    name="${GUI_NAMES[$i]}"
    action=join
    [[ "$i" -eq 0 ]] && action=create
    echo "启动 GUI $((i+1))/5：$name（$action）"
    (
        cd "$BUILD_DIR"
        export BOT_OR_FOLD_ONLINE=1 BOT_OR_FOLD_LOCAL=0 BOT_OR_FOLD_SERVER="$HOST:$PORT"
        export BOT_OR_FOLD_NAME="$name" BOT_OR_FOLD_ROOM="$ROOM_CODE"
        export BOT_OR_FOLD_AUTO_ROOM="$action" BOT_OR_FOLD_LANG=zh
        export BOT_OR_FOLD_READY_FILE="$RUN_DIR/gui-$i.ready"
        export HOLDEM_SESSION_FILE="$RUN_DIR/gui-$i.session"
        export HOLDEM_SETTINGS_FILE="$RUN_DIR/gui-$i.settings"
        exec "$GUI_BIN"
    ) >"$RUN_DIR/gui-$i.log" 2>&1 &
    GUI_PIDS+=("$!")
    wait_for_room "$RUN_DIR/gui-$i.ready" "${GUI_PIDS[$i]}"
    if [[ "$i" -eq 0 ]]; then
        ROOM_CODE="$code"
        echo "房间已创建：$ROOM_CODE"
    fi
done

for i in 0 1 2 3; do
    echo "启动 CLI $((i+1))/4：${CLI_NAMES[$i]}（加入 $ROOM_CODE）"
    # %q 的输出由 bash 解释，玩家名、路径不参与命令拼接执行。
    printf -v command 'exec env BOT_OR_FOLD_READY_FILE=%q %q --connect %q --name %q --room %q --lang zh' \
        "$RUN_DIR/cli-$i.ready" "$BUILD_DIR/holdem_cli" "$HOST:$PORT" "${CLI_NAMES[$i]}" "$ROOM_CODE"
    printf -v pid_command 'echo $$ > %q; %s' "$RUN_DIR/cli-$i.pid" "$command"
    printf -v wrapper '%q -c %q' "$BASH" "$pid_command"
    if [[ "$OPEN_TERMINAL" -eq 1 ]]; then
        terminal="$(readlink -f "$(command -v x-terminal-emulator)")"
        case "$(basename "$terminal")" in
            ptyxis|gnome-terminal|kgx) terminal_args=(--) ;;
            *) terminal_args=(-e) ;;
        esac
        "$terminal" "${terminal_args[@]}" script -q -f -e -c "$wrapper" "$RUN_DIR/cli-$i.log" \
            >"$RUN_DIR/terminal-$i.log" 2>&1 &
        TERMINAL_PIDS+=("$!")
    else
        # FIFO 双向打开以保留输入端；后台 CLI 仍拥有真正的 PTY，不因 EOF 退出。
        mkfifo "$RUN_DIR/cli-$i.input"
        (
            exec 3<>"$RUN_DIR/cli-$i.input"
            exec script -q -f -e -c "$wrapper" "$RUN_DIR/cli-$i.log" <&3
        ) >"$RUN_DIR/cli-$i.console" 2>&1 &
        CLI_PIDS+=("$!")
    fi
    wait_for_room "$RUN_DIR/cli-$i.ready" "" "$RUN_DIR/cli-$i.pid"
done

echo "九人已确认进入同一房间：$ROOM_CODE（5 GUI + 4 CLI）"
echo "请自行入座、准备，由 Alice（或第一个 GUI 玩家）开始牌局。"
echo "日志及独立设置：$RUN_DIR"
[[ "$SMOKE_TEST" -eq 1 ]] && exit 0

echo "Ctrl+C 结束本次测试。"
# 关闭单个客户端是有效的稳定性测试场景：保留服务器和其他客户端，
# 不要因为某个 GUI/CLI 退出就把整场联调结束。
declare -A reported_closed=()
while kill -0 "$SERVER_PID" 2>/dev/null; do
    for pid in "${GUI_PIDS[@]}"; do
        if ! kill -0 "$pid" 2>/dev/null && [[ -z "${reported_closed[$pid]:-}" ]]; then
            reported_closed[$pid]=1
            echo "GUI 已关闭（PID $pid），服务器和其他客户端继续运行。"
        fi
    done
    for file in "$RUN_DIR"/cli-*.pid; do
        read -r pid < "$file" || continue
        if ! kill -0 "$pid" 2>/dev/null && [[ -z "${reported_closed[$pid]:-}" ]]; then
            reported_closed[$pid]=1
            echo "CLI 已关闭（PID $pid），服务器和其他客户端继续运行。"
        fi
    done
    sleep 1
done
echo "服务器已退出。"
exit 1
