#!/bin/bash
# 启动聊天室服务器：写入 PID 文件，处理重复启动与过期 PID 文件
set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR" || exit 1

PID_FILE="$ROOT_DIR/logs/chat_server.pid"
OUT_LOG="$ROOT_DIR/logs/server_stdout.log"
PORT="${1:-9000}"

mkdir -p "$ROOT_DIR/logs"

# 判断 PID 是否为本项目 chat_server 主进程（避免误判 PID 复用）
is_server_pid() {
    local pid="$1"
    [ -n "$pid" ] || return 1
    case "$pid" in
        *[!0-9]*) return 1 ;;
    esac
    kill -0 "$pid" 2>/dev/null || return 1
    if [ -r "/proc/$pid/comm" ]; then
        [ "$(cat "/proc/$pid/comm" 2>/dev/null)" = "chat_server" ] || return 1
    fi
    return 0
}

# 处理 PID 文件：正在运行则拒绝重复启动，过期则清理
if [ -f "$PID_FILE" ]; then
    OLD_PID="$(cat "$PID_FILE" 2>/dev/null | tr -d '[:space:]')"
    if is_server_pid "$OLD_PID"; then
        echo "服务器已在运行 (PID: $OLD_PID)，请勿重复启动"
        exit 1
    fi
    echo "发现过期 PID 文件 (PID: ${OLD_PID:-空})，已清理"
    rm -f "$PID_FILE"
fi

if [ ! -x "./chat_server" ]; then
    echo "未找到可执行文件 ./chat_server，请先执行 make all"
    exit 1
fi

nohup ./chat_server "$PORT" >> "$OUT_LOG" 2>&1 &
PID=$!
echo "$PID" > "$PID_FILE"

# 短暂等待，确认进程成功启动且未立即退出
sleep 0.5
if ! is_server_pid "$PID"; then
    echo "服务器启动失败，请查看输出日志: $OUT_LOG"
    rm -f "$PID_FILE"
    exit 1
fi

echo "服务器已启动 (PID: $PID, TCP 端口: $PORT, UDP 端口: 9001)"
echo "PID 文件: $PID_FILE"
echo "聊天日志: $ROOT_DIR/logs/chatroom.log"
echo "进程输出: $OUT_LOG"
