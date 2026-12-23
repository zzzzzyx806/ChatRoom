#include "tcp_server.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common.h"
#include "protocol.h"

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

static void handle_client(int client_fd, const struct sockaddr_in *addr)
{
    char ip[INET_ADDRSTRLEN];
    if (inet_ntop(AF_INET, &addr->sin_addr, ip, sizeof(ip)) == NULL) {
        snprintf(ip, sizeof(ip), "unknown");
    }
    unsigned int client_port = (unsigned int)ntohs(addr->sin_port);
    printf("[TCP] 客户端已连接: %s:%u\n", ip, client_port);

    LineReader reader;
    proto_reader_init(&reader, client_fd);

    char line[PROTO_MAX_LINE_LEN];
    char reply[PROTO_MAX_LINE_LEN + 32];

    for (;;) {
        int rc = proto_recv_line(&reader, line, sizeof(line));
        if (rc == 0) {
            printf("[TCP] 客户端断开: %s:%u\n", ip, client_port);
            break;
        }
        if (rc == ERR_INVALID_PROTO) {
            printf("[TCP] %s:%u 消息过长，已丢弃\n", ip, client_port);
            if (proto_send_line(client_fd,
                                PROTO_RESP_ERROR "|LINE_TOO_LONG") != ERR_OK) {
                printf("[TCP] 回复失败，断开 %s:%u\n", ip, client_port);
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
            if (proto_send_line(client_fd, PROTO_RESP_BYE) != ERR_OK) {
                printf("[TCP] 回复失败，断开 %s:%u\n", ip, client_port);
            }
            printf("[TCP] 客户端主动退出: %s:%u\n", ip, client_port);
            break;
        }

        int n = snprintf(reply, sizeof(reply), "%s|%s",
                         PROTO_RESP_ECHO, line);
        if (n < 0 || (size_t)n > PROTO_MAX_LINE_LEN - 2) {
            if (proto_send_line(client_fd,
                                PROTO_RESP_ERROR "|REPLY_TOO_LONG") != ERR_OK) {
                printf("[TCP] 回复失败，断开 %s:%u\n", ip, client_port);
                break;
            }
            continue;
        }

        if (proto_send_line(client_fd, reply) != ERR_OK) {
            printf("[TCP] 发送失败，断开 %s:%u\n", ip, client_port);
            break;
        }
    }
}

int tcp_server_run(uint16_t port)
{
    int listen_fd = tcp_server_create_listener(port);
    if (listen_fd < 0) {
        return listen_fd;
    }

    printf("[TCP] 服务器监听端口 %u\n", (unsigned int)port);

    int result = ERR_OK;
    for (;;) {
        struct sockaddr_in client_addr;
        socklen_t addr_len = sizeof(client_addr);

        int client_fd = accept(listen_fd, (struct sockaddr *)&client_addr,
                               &addr_len);
        if (client_fd < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("accept");
            result = ERR_ACCEPT;
            break;
        }

        handle_client(client_fd, &client_addr);
        close(client_fd);
    }

    close(listen_fd);
    return result;
}
