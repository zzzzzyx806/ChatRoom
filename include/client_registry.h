#ifndef CHATROOM_CLIENT_REGISTRY_H
#define CHATROOM_CLIENT_REGISTRY_H

#include <netinet/in.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#include "common.h"

/*
 * 客户端注册表模块。
 * 负责：
 *   - 连接数量统计与最大连接数限制
 *   - 已登录用户槽位管理、重复用户名检测与 session_id 生成
 *   - 用户登录/注销与在线用户查询
 * 心跳状态维护见 client_heartbeat.h，消息发送见 client_messaging.h。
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

/* 初始化/销毁客户端注册表，成功返回 ERR_OK */
int client_registry_init(ClientManager *manager);
void client_registry_destroy(ClientManager *manager);

/*
 * 连接计数：accept 成功后调用 acquire，连接关闭后调用 release。
 * 超过 MAX_CLIENTS 时 acquire 返回 ERR_CLIENT_FULL。
 */
int client_registry_acquire_connection(ClientManager *manager);
void client_registry_release_connection(ClientManager *manager);

/*
 * 用户登录：检查用户名合法性与是否重复，成功后分配槽位并生成 session_id。
 * 返回值：ERR_OK / ERR_INVALID_ARG / ERR_USER_EXISTS / ERR_CLIENT_FULL / ERR_UNKNOWN
 */
int client_registry_login(ClientManager *manager, int client_fd,
                          const char *username,
                          char *session_id, size_t session_id_size);

/*
 * 根据 client_fd 注销用户（主动退出或异常断开时调用）。
 * 返回值：1 表示确实注销了一个在线用户；0 表示用户不存在（例如已被心跳检测清理）。
 */
int client_registry_logout_by_fd(ClientManager *manager, int client_fd);

/* 获取当前已登录用户数 / 当前连接数 */
int client_registry_get_user_count(ClientManager *manager);
int client_registry_get_connection_count(ClientManager *manager);

/* 判断指定用户名的用户是否在线 */
int client_registry_has_user(ClientManager *manager, const char *username);

/* 生成逗号分隔的在线用户名列表，例如 "Alice,Bob,Charlie" */
int client_registry_build_userlist(ClientManager *manager,
                                   char *out, size_t out_size);

#endif /* CHATROOM_CLIENT_REGISTRY_H */
