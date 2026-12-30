#include "tcp_client_session.h"

#include <arpa/inet.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "client_messaging.h"
#include "client_registry.h"
#include "common.h"
#include "message_queue.h"
#include "protocol.h"
#include "server_command_dispatcher.h"
#include "server_event_publisher.h"

typedef struct {
    int client_fd;
    struct sockaddr_in addr;
    ServerContext *ctx;
} ClientSession;

/* 处理登录协议：成功回复 LOGIN_OK 并发布上线事件，失败回复对应错误原因 */
static int handle_login_command(ServerContext *ctx, int client_fd,
                                const char *name, int *logged_in,
                                char *username, size_t username_size,
                                char *reply, size_t reply_size)
{
    ClientManager *manager = ctx->manager;
    char session_id[MAX_SESSION_ID_LEN];

    if (*logged_in) {
        return client_messaging_send_to_fd(manager, client_fd,
                                           PROTO_RESP_ERROR "|ALREADY_LOGGED_IN");
    }

    int lrc = client_registry_login(manager, client_fd, name,
                                    session_id, sizeof(session_id));
    int just_logged_in = 0;
    if (lrc == ERR_OK) {
        *logged_in = 1;
        just_logged_in = 1;
        snprintf(username, username_size, "%s", name);
        printf("[TCP] 用户 %s 登录成功 (在线用户数 %d/%d)\n",
               username, client_registry_get_user_count(manager), MAX_CLIENTS);
        snprintf(reply, reply_size, "%s|%s",
                 PROTO_RESP_LOGIN_OK, session_id);
    } else if (lrc == ERR_USER_EXISTS) {
        printf("[TCP] 用户名 %s 重复，拒绝登录\n", name);
        snprintf(reply, reply_size, "%s|USERNAME_EXISTS",
                 PROTO_RESP_LOGIN_FAIL);
    } else if (lrc == ERR_INVALID_ARG) {
        snprintf(reply, reply_size, "%s|INVALID_USERNAME",
                 PROTO_RESP_LOGIN_FAIL);
    } else if (lrc == ERR_CLIENT_FULL) {
        snprintf(reply, reply_size, "%s|SERVER_FULL",
                 PROTO_RESP_LOGIN_FAIL);
    } else {
        snprintf(reply, reply_size, "%s|INTERNAL_ERROR",
                 PROTO_RESP_LOGIN_FAIL);
    }

    int rc = client_messaging_send_to_fd(manager, client_fd, reply);
    if (rc != ERR_OK) {
        return rc;
    }

    if (just_logged_in) {
        ChatMessage event;
        chat_message_init(&event, CHAT_MSG_LOGIN, username, "", "");
        server_event_publish(ctx, &event);
        printf("[TCP] 上线事件入队: %s\n", username);
    }
    return ERR_OK;
}

/*
 * 客户端会话线程：每个连接独立一个线程，负责登录、命令分发与断开清理。
 * 群聊、私聊、上下线通知均写入广播队列，由广播线程统一发送；
 * 聊天记录与上下线记录写入日志队列，由日志线程统一落盘。
 */
static void *client_session_thread(void *arg)
{
    ClientSession *session = (ClientSession *)arg;
    int fd = session->client_fd;
    ServerContext *ctx = session->ctx;
    ClientManager *manager = ctx->manager;

    char ip[INET_ADDRSTRLEN];
    if (inet_ntop(AF_INET, &session->addr.sin_addr, ip, sizeof(ip)) == NULL) {
        snprintf(ip, sizeof(ip), "unknown");
    }
    unsigned int client_port = (unsigned int)ntohs(session->addr.sin_port);
    printf("[TCP] 客户端已连接: %s:%u (连接数 %d/%d)\n",
           ip, client_port,
           client_registry_get_connection_count(manager), MAX_CLIENTS);

    LineReader reader;
    proto_reader_init(&reader, fd);

    char line[PROTO_MAX_LINE_LEN];
    char reply[PROTO_MAX_LINE_LEN + 64];
    char username[MAX_USERNAME_LEN];
    username[0] = '\0';

    int logged_in = 0;
    int abnormal_disconnect = 1;    /* 默认按异常断开处理，收到 QUIT 时置 0 */

    for (;;) {
        int rc = proto_recv_line(&reader, line, sizeof(line));
        if (rc == 0) {
            printf("[TCP] 客户端断开: %s:%u\n", ip, client_port);
            break;
        }
        if (rc == ERR_INVALID_PROTO) {
            printf("[TCP] %s:%u 消息过长，已丢弃\n", ip, client_port);
            if (client_messaging_send_to_fd(manager, fd,
                                            PROTO_RESP_ERROR "|LINE_TOO_LONG") != ERR_OK) {
                printf("[TCP] 发送失败，断开 %s:%u\n", ip, client_port);
                break;
            }
            continue;
        }
        if (rc < 0) {
            printf("[TCP] 接收失败 (%d)，断开 %s:%u\n", rc, ip, client_port);
            break;
        }

        printf("[TCP] %s:%u 收到: %s\n", ip, client_port, line);

        if (strcmp(line, PROTO_CMD_QUIT) == 0) {
            if (client_messaging_send_to_fd(manager, fd,
                                            PROTO_RESP_BYE) != ERR_OK) {
                printf("[TCP] 回复失败，断开 %s:%u\n", ip, client_port);
            }
            printf("[TCP] 客户端主动退出: %s:%u\n", ip, client_port);
            abnormal_disconnect = 0;
            break;
        }

        if (strncmp(line, PROTO_CMD_LOGIN "|",
                    sizeof(PROTO_CMD_LOGIN "|") - 1) == 0) {
            const char *name = line + sizeof(PROTO_CMD_LOGIN "|") - 1;
            if (handle_login_command(ctx, fd, name, &logged_in,
                                     username, sizeof(username),
                                     reply, sizeof(reply)) != ERR_OK) {
                printf("[TCP] 回复失败，断开 %s:%u\n", ip, client_port);
                break;
            }
            continue;
        }

        if (strcmp(line, PROTO_CMD_LOGIN) == 0) {
            if (client_messaging_send_to_fd(manager, fd,
                                            PROTO_RESP_LOGIN_FAIL "|INVALID_USERNAME") != ERR_OK) {
                break;
            }
            continue;
        }

        if (!logged_in) {
            if (client_messaging_send_to_fd(manager, fd,
                                            PROTO_RESP_ERROR "|NOT_LOGGED_IN") != ERR_OK) {
                break;
            }
            continue;
        }

        if (server_command_dispatch(ctx, fd, username, line) != ERR_OK) {
            printf("[TCP] 发送失败，断开 %s:%u\n", ip, client_port);
            break;
        }
    }

    /* 异常断开或主动退出都会走到这里，统一回收用户与连接资源 */
    if (logged_in) {
        int removed = client_registry_logout_by_fd(manager, fd);
        if (removed) {
            printf("[TCP] 用户 %s %s (在线用户数 %d/%d)\n",
                   username, abnormal_disconnect ? "异常断开" : "下线",
                   client_registry_get_user_count(manager), MAX_CLIENTS);
            ChatMessage event;
            chat_message_init(&event,
                              abnormal_disconnect ? CHAT_MSG_LOGOUT_ABNORMAL
                                                  : CHAT_MSG_LOGOUT,
                              username, "", "");
            server_event_publish(ctx, &event);
            printf("[TCP] %s事件入队: %s\n",
                   abnormal_disconnect ? "异常掉线" : "下线", username);
        } else {
            /* 用户已被心跳检测线程清理，避免重复广播下线事件 */
            printf("[TCP] 用户 %s 已由心跳检测清理，跳过重复下线事件\n",
                   username);
        }
    }

    close(fd);
    client_registry_release_connection(manager);
    printf("[TCP] 连接关闭: %s:%u (连接数 %d/%d)\n",
           ip, client_port,
           client_registry_get_connection_count(manager), MAX_CLIENTS);

    free(session);
    return NULL;
}

int tcp_client_session_start(ServerContext *ctx, int client_fd,
                             const struct sockaddr_in *addr)
{
    if (ctx == NULL || client_fd < 0 || addr == NULL) {
        return ERR_INVALID_ARG;
    }

    ClientSession *session = (ClientSession *)malloc(sizeof(*session));
    if (session == NULL) {
        fprintf(stderr, "[TCP] 内存不足，无法创建客户端会话\n");
        close(client_fd);
        client_registry_release_connection(ctx->manager);
        return ERR_NO_MEMORY;
    }
    session->client_fd = client_fd;
    session->addr = *addr;
    session->ctx = ctx;

    pthread_t tid;
    int pthread_rc = pthread_create(&tid, NULL, client_session_thread, session);
    if (pthread_rc != 0) {
        fprintf(stderr, "[TCP] pthread_create 失败: %s\n",
                strerror(pthread_rc));
        free(session);
        close(client_fd);
        client_registry_release_connection(ctx->manager);
        return ERR_THREAD;
    }

    /* 会话线程分离，结束时自动回收线程资源 */
    pthread_rc = pthread_detach(tid);
    if (pthread_rc != 0) {
        fprintf(stderr, "[TCP] pthread_detach 失败: %s\n",
                strerror(pthread_rc));
    }
    return ERR_OK;
}
