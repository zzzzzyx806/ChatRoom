#ifndef CHATROOM_CLIENT_HEARTBEAT_H
#define CHATROOM_CLIENT_HEARTBEAT_H

#include "client_registry.h"

/*
 * 客户端心跳状态模块。
 * 负责 UDP 心跳到达后的状态更新，以及按 CLOCK_MONOTONIC 时间检查超时用户：
 * 超过 HEARTBEAT_TIMEOUT_SEC 标记疑似掉线，再经过 HEARTBEAT_GRACE_SEC 确认离线。
 */

/* 心跳检测事件：疑似掉线标记或确认离线 */
typedef struct {
    char username[MAX_USERNAME_LEN];
    char session_id[MAX_SESSION_ID_LEN];
    int client_fd;
    int is_offline;                     /* 1=确认离线并已清理用户，0=标记疑似掉线 */
} HeartbeatEvent;

/*
 * 处理客户端 UDP 心跳：验证 session_id，成功后更新最后心跳时间与 UDP 地址，
 * 并清除疑似掉线标记。
 * 返回值：ERR_OK / ERR_INVALID_SESSION / ERR_INVALID_ARG。
 */
int client_heartbeat_update(ClientManager *manager,
                            const char *session_id,
                            const struct sockaddr_in *udp_addr,
                            int64_t now_ms);

/*
 * 心跳超时检查（加锁遍历在线用户）：
 *   - 超过 HEARTBEAT_TIMEOUT_SEC (15s) 未心跳：标记 suspect=1，生成 is_offline=0 事件
 *   - 再经过 HEARTBEAT_GRACE_SEC (10s) 仍未心跳：清理用户槽位（并关闭其 TCP fd），
 *     生成 is_offline=1 事件
 * 返回值：写入 events 的事件数量。
 */
int client_heartbeat_check(ClientManager *manager, int64_t now_ms,
                           HeartbeatEvent *events, int max_events);

#endif /* CHATROOM_CLIENT_HEARTBEAT_H */
