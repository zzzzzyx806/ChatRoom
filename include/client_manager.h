#ifndef CHATROOM_CLIENT_MANAGER_H
#define CHATROOM_CLIENT_MANAGER_H

#include <netinet/in.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#include "common.h"

/*
 * 用户管理模块（Phase 3~7）。
 * 负责：
 *   - 连接数量统计与最大连接数限制
 *   - 已登录用户的管理
 *   - 重复用户名检测
 *   - UDP 心跳时间戳、客户端 UDP 地址与疑似掉线/离线状态维护
 * 所有公开接口内部均加锁，调用者无需直接操作 mutex。
 */

typedef struct {
    int in_use;                         /* 槽位是否被已登录用户占用 */
    int client_fd;                      /* 该用户对应的 TCP Socket */
    char username[MAX_USERNAME_LEN];    /* 用户名 */
    char session_id[MAX_SESSION_ID_LEN];/* 服务器分配的会话标识 */
    int64_t last_heartbeat_ms;          /* 最近一次心跳时间（CLOCK_MONOTONIC 毫秒） */
    int suspect;                        /* 0 正常，1 超过 15 秒未心跳（疑似掉线） */
    int has_udp_addr;                   /* 是否已保存客户端 UDP 地址 */
    struct sockaddr_in udp_addr;        /* 最近一次心跳来源的客户端 UDP 地址 */
    pthread_mutex_t send_mutex;         /* 保护该用户的 TCP 发送操作 */
} Client;

typedef struct {
    Client clients[MAX_CLIENTS];        /* 用户槽位数组 */
    int count;                          /* 当前已登录用户数 */
    int connection_count;               /* 当前 TCP 连接数（含未登录） */
    pthread_mutex_t mutex;              /* 保护本结构体 */
} ClientManager;

/* 心跳检测事件：疑似掉线标记或确认离线 */
typedef struct {
    char username[MAX_USERNAME_LEN];
    char session_id[MAX_SESSION_ID_LEN];
    int client_fd;
    int is_offline;                     /* 1=确认离线并已清理用户，0=标记疑似掉线 */
} HeartbeatEvent;

/* 初始化/销毁用户管理器，成功返回 ERR_OK */
int client_manager_init(ClientManager *manager);
void client_manager_destroy(ClientManager *manager);

/*
 * 连接计数：accept 成功后调用 acquire，连接关闭后调用 release。
 * 超过 MAX_CLIENTS 时 acquire 返回 ERR_CLIENT_FULL。
 */
int client_manager_acquire_connection(ClientManager *manager);
void client_manager_release_connection(ClientManager *manager);

/*
 * 用户登录：检查用户名合法性与是否重复，成功后分配槽位并生成 session_id。
 * 返回值：ERR_OK / ERR_INVALID_ARG / ERR_USER_EXISTS / ERR_CLIENT_FULL / ERR_UNKNOWN
 */
int client_manager_login(ClientManager *manager, int client_fd,
                         const char *username,
                         char *session_id, size_t session_id_size);

/*
 * 根据 client_fd 注销用户（主动退出或异常断开时调用）。
 * 返回值：1 表示确实注销了一个在线用户；0 表示用户不存在（例如已被心跳检测清理）。
 */
int client_manager_logout_by_fd(ClientManager *manager, int client_fd);

/*
 * 处理客户端 UDP 心跳：验证 session_id，成功后更新最后心跳时间与 UDP 地址，
 * 并清除疑似掉线标记。
 * 返回值：ERR_OK / ERR_INVALID_SESSION / ERR_INVALID_ARG。
 */
int client_manager_update_heartbeat(ClientManager *manager,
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
int client_manager_check_heartbeats(ClientManager *manager, int64_t now_ms,
                                    HeartbeatEvent *events, int max_events);

/* 获取当前已登录用户数 / 当前连接数 */
int client_manager_get_user_count(ClientManager *manager);
int client_manager_get_connection_count(ClientManager *manager);

/*
 * 向指定用户名的在线用户发送一行消息（内部加锁）。
 * 返回值：ERR_OK / ERR_USER_NOT_FOUND / ERR_SEND 等。
 */
int client_manager_send_to_user(ClientManager *manager,
                                const char *username, const char *line);

/*
 * 向指定 TCP 连接发送一行消息（已登录用户在 send_mutex 保护下发，
 * 未登录连接直接发送）。用于客户端处理线程回复自身请求。
 */
int client_manager_send_to_fd(ClientManager *manager,
                              int client_fd, const char *line);

/*
 * 向所有在线用户广播一行消息；exclude_fd >= 0 时跳过该连接。
 * 返回 ERR_OK。
 */
int client_manager_broadcast(ClientManager *manager,
                             const char *line, int exclude_fd);

/* 向除指定用户名外的所有在线用户广播一行消息（用于上线通知） */
int client_manager_broadcast_except_user(ClientManager *manager,
                                         const char *line,
                                         const char *exclude_username);

/* 判断指定用户名的用户是否在线 */
int client_manager_has_user(ClientManager *manager, const char *username);

/* 生成逗号分隔的在线用户名列表，例如 "Alice,Bob,Charlie" */
int client_manager_build_userlist(ClientManager *manager,
                                  char *out, size_t out_size);

#endif /* CHATROOM_CLIENT_MANAGER_H */
