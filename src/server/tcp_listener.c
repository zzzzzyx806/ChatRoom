#include "tcp_listener.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "client_registry.h"
#include "common.h"
#include "protocol.h"
#include "tcp_client_session.h"

int tcp_listener_socket_create(uint16_t port)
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
 * TCP 监听线程：循环 accept，为每个新连接获取连接配额并交给会话模块处理。
 */
void *tcp_listener_accept_loop(void *arg)
{
    TcpListener *listener = (TcpListener *)arg;
    ServerContext *server = listener->server;
    ClientManager *manager = server->manager;
    listener->result = ERR_OK;

    for (;;) {
        struct sockaddr_in client_addr;
        socklen_t addr_len = sizeof(client_addr);

        int client_fd = accept(listener->listen_fd,
                               (struct sockaddr *)&client_addr, &addr_len);
        if (client_fd < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("accept");
            listener->result = ERR_ACCEPT;
            break;
        }

        int rc = client_registry_acquire_connection(manager);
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

        /* 会话模块接管 fd 与连接配额，失败时由其负责关闭与释放 */
        rc = tcp_client_session_start(server, client_fd, &client_addr);
        if (rc != ERR_OK) {
            printf("[TCP] 创建客户端会话失败 (%d)，已关闭新连接\n", rc);
        }
    }

    return NULL;
}
