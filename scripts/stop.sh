#!/bin/bash
# 停止聊天室服务器：发送 SIGTERM，等待回收，必要时强制终止并清理 PID 文件
set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR" || exit 1

PID_FILE="$ROOT_DIR/logs/chat_server.pid"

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

if [ ! -f "$PID_FILE" ]; then
    echo "服务器未运行（未找到 PID 文件）"
    exit 0
fi

PID="$(cat "$PID_FILE" 2>/dev/null | tr -d '[:space:]')"
if [ -z "$PID" ]; then
    echo "PID 文件为空或损坏，已清理"
    rm -f "$PID_FILE"
    exit 0
fi

if ! is_server_pid "$PID"; then
    echo "服务器未运行（PID 文件已过期: $PID），已清理"
    rm -f "$PID_FILE"
    exit 0
fi

# 记录工作子进程 PID，防止父进程被强杀后留下孤儿进程
CHILDREN="$(pgrep -P "$PID" 2>/dev/null || true)"

echo "正在停止服务器 (PID: $PID)..."
kill -TERM "$PID" 2>/dev/null || true

STOPPED=0
for _ in $(seq 1 100); do
    if ! kill -0 "$PID" 2>/dev/null; then
        STOPPED=1
        break
    fi
    sleep 0.1
done

if [ "$STOPPED" -eq 0 ]; then
    echo "优雅退出超时，强制终止服务器 (PID: $PID)"
    for cpid in $CHILDREN; do
        kill -KILL "$cpid" 2>/dev/null || true
    done
    kill -KILL "$PID" 2>/dev/null || true
    sleep 0.2
fi

# 清理可能残留的工作子进程
for cpid in $CHILDREN; do
    if kill -0 "$cpid" 2>/dev/null; then
        kill -TERM "$cpid" 2>/dev/null || true
    fi
done

rm -f "$PID_FILE"
echo "服务器已停止 (PID: $PID)"
