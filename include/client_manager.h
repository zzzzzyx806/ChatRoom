#ifndef CHATROOM_CLIENT_MANAGER_H
#define CHATROOM_CLIENT_MANAGER_H

#include <pthread.h>
#include <stddef.h>

#include "common.h"

/*
 * 用户管理模块（Phase 3）。
 * 负责：
 *   - 连接数量统计与最大连接数限制
 *   - 已登录用户的管理
 *   - 重复用户名检测
 * 所有公开接口内部均加锁，调用者无需直接操作 mutex。
 */

typedef struct {
    int in_use;                         /* 槽位是否被已登录用户占用 */
    int client_fd;                      /* 该用户对应的 TCP Socket */
    char username[MAX_USERNAME_LEN];    /* 用户名 */
    char session_id[MAX_SESSION_ID_LEN];/* 服务器分配的会话标识 */
    pthread_mutex_t send_mutex;         /* 保护该用户的 TCP 发送操作 */
} Client;

typedef struct {
    Client clients[MAX_CLIENTS];        /* 用户槽位数组 */
    int count;                          /* 当前已登录用户数 */
    int connection_count;               /* 当前 TCP 连接数（含未登录） */
    pthread_mutex_t mutex;              /* 保护本结构体 */
} ClientManager;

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

/* 根据 client_fd 注销用户（主动退出或异常断开时调用），用户不存在时静默返回 */
void client_manager_logout_by_fd(ClientManager *manager, int client_fd);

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
