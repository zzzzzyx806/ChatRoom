#!/bin/bash
# 查看聊天室服务器运行状态：根据 PID 文件判断运行中/未运行/过期 PID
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
    exit 1
fi

PID="$(cat "$PID_FILE" 2>/dev/null | tr -d '[:space:]')"
if [ -z "$PID" ]; then
    echo "服务器未运行（PID 文件为空或损坏）"
    exit 1
fi

if is_server_pid "$PID"; then
    CHILD_PID="$(pgrep -P "$PID" 2>/dev/null | head -n 1)"
    if [ -n "$CHILD_PID" ]; then
        echo "服务器正在运行 (主进程 PID: $PID, 工作子进程 PID: $CHILD_PID)"
    else
        echo "服务器正在运行 (主进程 PID: $PID, 工作子进程启动中或已退出)"
    fi
    echo "PID 文件: $PID_FILE"
    echo "聊天日志: $ROOT_DIR/logs/chatroom.log"
    exit 0
fi

echo "服务器未运行（PID 文件已过期: $PID）"
exit 1
