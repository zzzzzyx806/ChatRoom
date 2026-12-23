#include "tcp_server.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common.h"
#include "logger.h"
#include "message_queue.h"
#include "protocol.h"
#include "server.h"
#include "udp_server.h"

typedef struct {
    int listen_fd;
    ServerContext *server;
    int result;
} AcceptArg;

int tcp_server_create_listener(uint16_t port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return ERR_SOCKET;
    }

    /* 端口复用，避免服务重启时 bind 因 TIME_WAIT 失败 */
    int opt = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt");
        close(fd);
        return ERR_SOCKET;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(fd);
        return ERR_BIND;
    }

    if (listen(fd, LISTEN_BACKLOG) < 0) {
        perror("listen");
        close(fd);
        return ERR_LISTEN;
    }

    return fd;
}

/* 将同一条事件同时写入日志队列与广播队列 */
static void enqueue_event(ServerContext *ctx, const ChatMessage *msg)
{
    message_queue_push(ctx->log_queue, msg);
    message_queue_push(ctx->chat_queue, msg);
}

/*
 * 客户端处理线程：每个连接独立一个线程，负责登录、业务解析与事件入队。
 * 群聊、私聊、上下线通知均写入广播队列，由广播线程统一发送；
 * 聊天记录与上下线记录写入日志队列，由日志线程统一落盘。
 */
static void *client_thread(void *arg)
{
    ClientArg *client = (ClientArg *)arg;
    int fd = client->client_fd;
    ServerContext *ctx = client->ctx;
    ClientManager *manager = ctx->manager;

    char ip[INET_ADDRSTRLEN];
    if (inet_ntop(AF_INET, &client->addr.sin_addr, ip, sizeof(ip)) == NULL) {
        snprintf(ip, sizeof(ip), "unknown");
    }
    unsigned int client_port = (unsigned int)ntohs(client->addr.sin_port);
    printf("[TCP] 客户端已连接: %s:%u (连接数 %d/%d)\n",
           ip, client_port,
           client_manager_get_connection_count(manager), MAX_CLIENTS);

    LineReader reader;
    proto_reader_init(&reader, fd);

    char line[PROTO_MAX_LINE_LEN];
    char reply[PROTO_MAX_LINE_LEN + 64];
    char session_id[MAX_SESSION_ID_LEN];
    char username[MAX_USERNAME_LEN];

    int logged_in = 0;
    int abnormal_disconnect = 1;    /* 默认按异常断开处理，收到 QUIT 时置 0 */
    username[0] = '\0';

    for (;;) {
        int rc = proto_recv_line(&reader, line, sizeof(line));
        if (rc == 0) {
            printf("[TCP] 客户端断开: %s:%u\n", ip, client_port);
            break;
        }
        if (rc == ERR_INVALID_PROTO) {
            printf("[TCP] %s:%u 消息过长，已丢弃\n", ip, client_port);
            if (client_manager_send_to_fd(manager, fd,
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
            if (client_manager_send_to_fd(manager, fd, PROTO_RESP_BYE) != ERR_OK) {
                printf("[TCP] 回复失败，断开 %s:%u\n", ip, client_port);
            }
            printf("[TCP] 客户端主动退出: %s:%u\n", ip, client_port);
            abnormal_disconnect = 0;
            break;
        }

        if (strncmp(line, PROTO_CMD_LOGIN "|",
                    sizeof(PROTO_CMD_LOGIN "|") - 1) == 0) {
            const char *name = line + sizeof(PROTO_CMD_LOGIN "|") - 1;
            if (logged_in) {
                if (client_manager_send_to_fd(manager, fd,
                                              PROTO_RESP_ERROR "|ALREADY_LOGGED_IN") != ERR_OK) {
                    break;
                }
                continue;
            }

            int lrc = client_manager_login(manager, fd, name,
                                           session_id, sizeof(session_id));
            int just_logged_in = 0;
            if (lrc == ERR_OK) {
                logged_in = 1;
                just_logged_in = 1;
                snprintf(username, sizeof(username), "%s", name);
                printf("[TCP] 用户 %s 登录成功 (在线用户数 %d/%d)\n",
                       username, client_manager_get_user_count(manager),
                       MAX_CLIENTS);
                snprintf(reply, sizeof(reply), "%s|%s",
                         PROTO_RESP_LOGIN_OK, session_id);
            } else if (lrc == ERR_USER_EXISTS) {
                printf("[TCP] 用户名 %s 重复，拒绝登录 %s:%u\n",
                       name, ip, client_port);
                snprintf(reply, sizeof(reply), "%s|USERNAME_EXISTS",
                         PROTO_RESP_LOGIN_FAIL);
            } else if (lrc == ERR_INVALID_ARG) {
                snprintf(reply, sizeof(reply), "%s|INVALID_USERNAME",
                         PROTO_RESP_LOGIN_FAIL);
            } else if (lrc == ERR_CLIENT_FULL) {
                snprintf(reply, sizeof(reply), "%s|SERVER_FULL",
                         PROTO_RESP_LOGIN_FAIL);
            } else {
                snprintf(reply, sizeof(reply), "%s|INTERNAL_ERROR",
                         PROTO_RESP_LOGIN_FAIL);
            }

            if (client_manager_send_to_fd(manager, fd, reply) != ERR_OK) {
                printf("[TCP] 回复失败，断开 %s:%u\n", ip, client_port);
                break;
            }

            if (just_logged_in) {
                ChatMessage event;
                chat_message_init(&event, CHAT_MSG_LOGIN, username, "", "");
                enqueue_event(ctx, &event);
                printf("[TCP] 上线事件入队: %s\n", username);
            }
            continue;
        }

        if (strcmp(line, PROTO_CMD_LOGIN) == 0) {
            if (client_manager_send_to_fd(manager, fd,
                                          PROTO_RESP_LOGIN_FAIL "|INVALID_USERNAME") != ERR_OK) {
                break;
            }
            continue;
        }

        if (!logged_in) {
            if (client_manager_send_to_fd(manager, fd,
                                          PROTO_RESP_ERROR "|NOT_LOGGED_IN") != ERR_OK) {
                break;
            }
            continue;
        }

        /* 在线用户列表查询（直接回复请求者，不经过广播队列） */
        if (strcmp(line, PROTO_CMD_LIST) == 0) {
            char users[PROTO_MAX_LINE_LEN];
            if (client_manager_build_userlist(manager, users, sizeof(users)) != ERR_OK) {
                users[0] = '\0';
            }
            snprintf(reply, sizeof(reply), "%s|%s",
                     PROTO_RESP_USERLIST, users);
            if (client_manager_send_to_fd(manager, fd, reply) != ERR_OK) {
                printf("[TCP] 发送失败，断开 %s:%u\n", ip, client_port);
                break;
            }
            continue;
        }

        /* 群聊消息：MSG|<内容> -> 写入广播队列与日志队列 */
        if (strncmp(line, PROTO_CMD_MSG "|",
                    sizeof(PROTO_CMD_MSG "|") - 1) == 0) {
            const char *content = line + sizeof(PROTO_CMD_MSG "|") - 1;
            if (content[0] == '\0') {
                if (client_manager_send_to_fd(manager, fd,
                                              PROTO_RESP_ERROR "|INVALID_FORMAT") != ERR_OK) {
                    break;
                }
                continue;
            }
            if (strlen(content) >= MAX_MSG_CONTENT_LEN) {
                if (client_manager_send_to_fd(manager, fd,
                                              PROTO_RESP_ERROR "|MESSAGE_TOO_LONG") != ERR_OK) {
                    break;
                }
                continue;
            }
            ChatMessage msg;
            chat_message_init(&msg, CHAT_MSG_GROUP, username, "", content);
            enqueue_event(ctx, &msg);
            continue;
        }

        if (strcmp(line, PROTO_CMD_MSG) == 0) {
            if (client_manager_send_to_fd(manager, fd,
                                          PROTO_RESP_ERROR "|INVALID_FORMAT") != ERR_OK) {
                break;
            }
            continue;
        }

        /* 私聊消息：PRIVATE|<目标>|<内容> -> 检查目标后写入广播队列与日志队列 */
        if (strncmp(line, PROTO_CMD_PRIVATE "|",
                    sizeof(PROTO_CMD_PRIVATE "|") - 1) == 0) {
            const char *rest = line + sizeof(PROTO_CMD_PRIVATE "|") - 1;
            const char *sep = strchr(rest, PROTO_FIELD_SEP);
            if (sep == NULL || sep == rest || sep[1] == '\0') {
                if (client_manager_send_to_fd(manager, fd,
                                              PROTO_RESP_ERROR "|INVALID_FORMAT") != ERR_OK) {
                    break;
                }
                continue;
            }

            size_t target_len = (size_t)(sep - rest);
            if (target_len >= MAX_USERNAME_LEN) {
                if (client_manager_send_to_fd(manager, fd,
                                              PROTO_RESP_ERROR "|USER_NOT_FOUND") != ERR_OK) {
                    break;
                }
                continue;
            }
            char target[MAX_USERNAME_LEN];
            memcpy(target, rest, target_len);
            target[target_len] = '\0';
            const char *content = sep + 1;
            if (strlen(content) >= MAX_MSG_CONTENT_LEN) {
                if (client_manager_send_to_fd(manager, fd,
                                              PROTO_RESP_ERROR "|MESSAGE_TOO_LONG") != ERR_OK) {
                    break;
                }
                continue;
            }
            if (!client_manager_has_user(manager, target)) {
                if (client_manager_send_to_fd(manager, fd,
                                              PROTO_RESP_ERROR "|USER_NOT_FOUND") != ERR_OK) {
                    break;
                }
                continue;
            }

            ChatMessage msg;
            chat_message_init(&msg, CHAT_MSG_PRIVATE,
                              username, target, content);
            enqueue_event(ctx, &msg);
            continue;
        }

        if (strcmp(line, PROTO_CMD_PRIVATE) == 0) {
            if (client_manager_send_to_fd(manager, fd,
                                          PROTO_RESP_ERROR "|INVALID_FORMAT") != ERR_OK) {
                break;
            }
            continue;
        }

        /* 非法/未知消息统一回复错误，不影响连接继续使用 */
        if (client_manager_send_to_fd(manager, fd,
                                      PROTO_RESP_ERROR "|UNKNOWN_COMMAND") != ERR_OK) {
            break;
        }
    }

    /* 异常断开或主动退出都会走到这里，统一回收用户与连接资源 */
    if (logged_in) {
        int removed = client_manager_logout_by_fd(manager, fd);
        if (removed) {
            printf("[TCP] 用户 %s %s (在线用户数 %d/%d)\n",
                   username, abnormal_disconnect ? "异常断开" : "下线",
                   client_manager_get_user_count(manager), MAX_CLIENTS);
            ChatMessage event;
            chat_message_init(&event,
                              abnormal_disconnect ? CHAT_MSG_LOGOUT_ABNORMAL
                                                  : CHAT_MSG_LOGOUT,
                              username, "", "");
            enqueue_event(ctx, &event);
            printf("[TCP] %s事件入队: %s\n",
                   abnormal_disconnect ? "异常掉线" : "下线", username);
        } else {
            /* 用户已被心跳检测线程清理，避免重复广播下线事件 */
            printf("[TCP] 用户 %s 已由心跳检测清理，跳过重复下线事件\n",
                   username);
        }
    }

    close(fd);
    client_manager_release_connection(manager);
    printf("[TCP] 连接关闭: %s:%u (连接数 %d/%d)\n",
           ip, client_port,
           client_manager_get_connection_count(manager), MAX_CLIENTS);

    free(client);
    return NULL;
}

/*
 * TCP 监听线程：循环 accept，为每个新连接创建客户端处理线程。
 */
static void *tcp_accept_thread(void *arg)
{
    AcceptArg *ctx = (AcceptArg *)arg;
    ServerContext *server = ctx->server;
    ClientManager *manager = server->manager;
    ctx->result = ERR_OK;

    for (;;) {
        struct sockaddr_in client_addr;
        socklen_t addr_len = sizeof(client_addr);

        int client_fd = accept(ctx->listen_fd,
                               (struct sockaddr *)&client_addr, &addr_len);
        if (client_fd < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("accept");
            ctx->result = ERR_ACCEPT;
            break;
        }

        int rc = client_manager_acquire_connection(manager);
        if (rc == ERR_CLIENT_FULL) {
            printf("[TCP] 连接数已达上限 %d，拒绝新连接\n", MAX_CLIENTS);
            proto_send_line(client_fd, PROTO_RESP_ERROR "|SERVER_FULL");
            close(client_fd);
            continue;
        } else if (rc != ERR_OK) {
            printf("[TCP] 连接计数失败 (%d)，关闭新连接\n", rc);
            close(client_fd);
            continue;
        }

        ClientArg *client = (ClientArg *)malloc(sizeof(*client));
        if (client == NULL) {
            fprintf(stderr, "[TCP] 内存不足，无法创建客户端线程\n");
            client_manager_release_connection(manager);
            close(client_fd);
            continue;
        }
        client->client_fd = client_fd;
        client->addr = client_addr;
        client->ctx = server;

        pthread_t tid;
        int pthread_rc = pthread_create(&tid, NULL, client_thread, client);
        if (pthread_rc != 0) {
            fprintf(stderr, "[TCP] pthread_create 失败: %s\n",
                    strerror(pthread_rc));
            free(client);
            client_manager_release_connection(manager);
            close(client_fd);
            continue;
        }

        /* 客户端线程分离，结束时自动回收线程资源 */
        pthread_rc = pthread_detach(tid);
        if (pthread_rc != 0) {
            fprintf(stderr, "[TCP] pthread_detach 失败: %s\n",
                    strerror(pthread_rc));
        }
    }

    return NULL;
}

int tcp_server_run(uint16_t port)
{
    ClientManager manager;
    MessageQueue chat_queue;
    MessageQueue log_queue;
    Logger logger;

    int rc = client_manager_init(&manager);
    if (rc != ERR_OK) {
        fprintf(stderr, "用户管理器初始化失败: %d\n", rc);
        return rc;
    }
    rc = message_queue_init(&chat_queue);
    if (rc != ERR_OK) {
        fprintf(stderr, "广播队列初始化失败: %d\n", rc);
        client_manager_destroy(&manager);
        return rc;
    }
    rc = message_queue_init(&log_queue);
    if (rc != ERR_OK) {
        fprintf(stderr, "日志队列初始化失败: %d\n", rc);
        message_queue_destroy(&chat_queue);
        client_manager_destroy(&manager);
        return rc;
    }
    rc = logger_start(&logger, &log_queue, LOG_FILE_PATH);
    if (rc != ERR_OK) {
        fprintf(stderr, "日志线程启动失败: %d\n", rc);
        message_queue_destroy(&log_queue);
        message_queue_destroy(&chat_queue);
        client_manager_destroy(&manager);
        return rc;
    }

    int listen_fd = tcp_server_create_listener(port);
    if (listen_fd < 0) {
        logger_stop(&logger);
        message_queue_destroy(&log_queue);
        message_queue_destroy(&chat_queue);
        client_manager_destroy(&manager);
        return listen_fd;
    }

    ServerContext server_ctx;
    server_ctx.manager = &manager;
    server_ctx.chat_queue = &chat_queue;
    server_ctx.log_queue = &log_queue;

    pthread_t broadcast_tid;
    int pthread_rc = pthread_create(&broadcast_tid, NULL,
                                    broadcast_thread, &server_ctx);
    if (pthread_rc != 0) {
        fprintf(stderr, "pthread_create 失败: %s\n", strerror(pthread_rc));
        close(listen_fd);
        logger_stop(&logger);
        message_queue_destroy(&log_queue);
        message_queue_destroy(&chat_queue);
        client_manager_destroy(&manager);
        return ERR_THREAD;
    }

    printf("[TCP] 服务器监听端口 %u，最大连接数 %d\n",
           (unsigned int)port, MAX_CLIENTS);
    printf("[LOG] 日志线程已启动，日志文件: %s\n", LOG_FILE_PATH);

    /* 启动服务端 UDP 模块：UDP Socket + 心跳接收线程 + 心跳检测线程 */
    UdpServer udp;
    int udp_rc = udp_server_start(&udp, &server_ctx, UDP_PORT);
    if (udp_rc != ERR_OK) {
        fprintf(stderr, "UDP 服务启动失败: %d\n", udp_rc);
        message_queue_shutdown(&chat_queue);
        message_queue_shutdown(&log_queue);
        pthread_join(broadcast_tid, NULL);
        logger_stop(&logger);
        close(listen_fd);
        message_queue_destroy(&log_queue);
        message_queue_destroy(&chat_queue);
        client_manager_destroy(&manager);
        return udp_rc;
    }

    AcceptArg accept_ctx;
    accept_ctx.listen_fd = listen_fd;
    accept_ctx.server = &server_ctx;
    accept_ctx.result = ERR_OK;

    pthread_t accept_tid;
    pthread_rc = pthread_create(&accept_tid, NULL,
                                tcp_accept_thread, &accept_ctx);
    if (pthread_rc != 0) {
        fprintf(stderr, "pthread_create 失败: %s\n", strerror(pthread_rc));
        udp_server_stop(&udp);
        message_queue_shutdown(&chat_queue);
        message_queue_shutdown(&log_queue);
        pthread_join(broadcast_tid, NULL);
        logger_stop(&logger);
        close(listen_fd);
        message_queue_destroy(&log_queue);
        message_queue_destroy(&chat_queue);
        client_manager_destroy(&manager);
        return ERR_THREAD;
    }

    pthread_join(accept_tid, NULL);
    int result = accept_ctx.result;

    /* 先停止 UDP 线程，再唤醒并回收广播线程与日志线程，最后销毁同步对象 */
    udp_server_stop(&udp);
    message_queue_shutdown(&chat_queue);
    message_queue_shutdown(&log_queue);
    pthread_join(broadcast_tid, NULL);
    logger_stop(&logger);

    close(listen_fd);
    message_queue_destroy(&log_queue);
    message_queue_destroy(&chat_queue);
    client_manager_destroy(&manager);
    return result;
}
