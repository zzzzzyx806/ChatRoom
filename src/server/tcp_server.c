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
#include "protocol.h"

typedef struct {
    int listen_fd;
    ClientManager *manager;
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

/*
 * 客户端处理线程：每个连接独立一个线程，负责登录、消息处理与资源回收。
 * 线程被设置为 detached，结束时自动释放线程资源。
 */
static void *client_thread(void *arg)
{
    ClientArg *client = (ClientArg *)arg;
    int fd = client->client_fd;
    ClientManager *manager = client->manager;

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
    username[0] = '\0';

    for (;;) {
        int rc = proto_recv_line(&reader, line, sizeof(line));
        if (rc == 0) {
            printf("[TCP] 客户端断开: %s:%u\n", ip, client_port);
            break;
        }
        if (rc == ERR_INVALID_PROTO) {
            printf("[TCP] %s:%u 消息过长，已丢弃\n", ip, client_port);
            if (proto_send_line(fd, PROTO_RESP_ERROR "|LINE_TOO_LONG") != ERR_OK) {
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
            if (proto_send_line(fd, PROTO_RESP_BYE) != ERR_OK) {
                printf("[TCP] 回复失败，断开 %s:%u\n", ip, client_port);
            }
            printf("[TCP] 客户端主动退出: %s:%u\n", ip, client_port);
            break;
        }

        if (strncmp(line, PROTO_CMD_LOGIN "|",
                    sizeof(PROTO_CMD_LOGIN "|") - 1) == 0) {
            const char *name = line + sizeof(PROTO_CMD_LOGIN "|") - 1;
            if (logged_in) {
                if (proto_send_line(fd, PROTO_RESP_ERROR "|ALREADY_LOGGED_IN") != ERR_OK) {
                    break;
                }
                continue;
            }

            int lrc = client_manager_login(manager, fd, name,
                                           session_id, sizeof(session_id));
            if (lrc == ERR_OK) {
                logged_in = 1;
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

            if (proto_send_line(fd, reply) != ERR_OK) {
                printf("[TCP] 回复失败，断开 %s:%u\n", ip, client_port);
                break;
            }
            continue;
        }

        if (strcmp(line, PROTO_CMD_LOGIN) == 0) {
            if (proto_send_line(fd, PROTO_RESP_LOGIN_FAIL "|INVALID_USERNAME") != ERR_OK) {
                break;
            }
            continue;
        }

        if (!logged_in) {
            if (proto_send_line(fd, PROTO_RESP_ERROR "|NOT_LOGGED_IN") != ERR_OK) {
                break;
            }
            continue;
        }

        /* Phase 3 仍使用回显回复；后续阶段将改为消息队列广播 */
        int n = snprintf(reply, sizeof(reply), "%s|%s",
                         PROTO_RESP_ECHO, line);
        if (n < 0 || (size_t)n > PROTO_MAX_LINE_LEN - 2) {
            if (proto_send_line(fd, PROTO_RESP_ERROR "|REPLY_TOO_LONG") != ERR_OK) {
                printf("[TCP] 回复失败，断开 %s:%u\n", ip, client_port);
                break;
            }
            continue;
        }
        if (proto_send_line(fd, reply) != ERR_OK) {
            printf("[TCP] 发送失败，断开 %s:%u\n", ip, client_port);
            break;
        }
    }

    /* 异常断开或主动退出都会走到这里，统一回收用户与连接资源 */
    if (logged_in) {
        client_manager_logout_by_fd(manager, fd);
        printf("[TCP] 用户 %s 下线 (在线用户数 %d/%d)\n",
               username, client_manager_get_user_count(manager), MAX_CLIENTS);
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

        int rc = client_manager_acquire_connection(ctx->manager);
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
            client_manager_release_connection(ctx->manager);
            close(client_fd);
            continue;
        }
        client->client_fd = client_fd;
        client->addr = client_addr;
        client->manager = ctx->manager;

        pthread_t tid;
        int pthread_rc = pthread_create(&tid, NULL, client_thread, client);
        if (pthread_rc != 0) {
            fprintf(stderr, "[TCP] pthread_create 失败: %s\n",
                    strerror(pthread_rc));
            free(client);
            client_manager_release_connection(ctx->manager);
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
    int rc = client_manager_init(&manager);
    if (rc != ERR_OK) {
        fprintf(stderr, "用户管理器初始化失败: %d\n", rc);
        return rc;
    }

    int listen_fd = tcp_server_create_listener(port);
    if (listen_fd < 0) {
        client_manager_destroy(&manager);
        return listen_fd;
    }

    printf("[TCP] 服务器监听端口 %u，最大连接数 %d\n",
           (unsigned int)port, MAX_CLIENTS);

    AcceptArg ctx;
    ctx.listen_fd = listen_fd;
    ctx.manager = &manager;
    ctx.result = ERR_OK;

    pthread_t accept_tid;
    int pthread_rc = pthread_create(&accept_tid, NULL, tcp_accept_thread, &ctx);
    if (pthread_rc != 0) {
        fprintf(stderr, "pthread_create 失败: %s\n", strerror(pthread_rc));
        close(listen_fd);
        client_manager_destroy(&manager);
        return ERR_THREAD;
    }

    pthread_join(accept_tid, NULL);
    int result = ctx.result;

    close(listen_fd);
    client_manager_destroy(&manager);
    return result;
}
