#include "udp_server.h"

#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common.h"
#include "heartbeat_monitor.h"
#include "udp_heartbeat_receiver.h"

int udp_server_start(UdpServer *udp, ServerContext *server, uint16_t port)
{
    if (udp == NULL || server == NULL) {
        return ERR_INVALID_ARG;
    }

    memset(udp, 0, sizeof(*udp));
    udp->fd = -1;
    udp->port = port;
    udp->server = server;

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        perror("udp socket");
        return ERR_SOCKET;
    }

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("udp bind");
        close(fd);
        return ERR_BIND;
    }

    udp->fd = fd;
    udp->running = 1;

    int rc = pthread_create(&udp->recv_thread, NULL,
                            udp_heartbeat_receiver_thread, udp);
    if (rc != 0) {
        fprintf(stderr, "pthread_create(udp recv) 失败: %s\n", strerror(rc));
        close(fd);
        udp->fd = -1;
        udp->running = 0;
        return ERR_THREAD;
    }
    udp->recv_started = 1;

    rc = pthread_create(&udp->check_thread, NULL,
                        heartbeat_monitor_thread, udp);
    if (rc != 0) {
        fprintf(stderr, "pthread_create(heartbeat check) 失败: %s\n",
                strerror(rc));
        udp->running = 0;
        pthread_join(udp->recv_thread, NULL);
        udp->recv_started = 0;
        close(fd);
        udp->fd = -1;
        return ERR_THREAD;
    }
    udp->check_started = 1;

    printf("[UDP] UDP 心跳服务监听端口 %u，心跳接收线程与心跳检测线程已启动\n",
           (unsigned int)port);
    return ERR_OK;
}

void udp_server_stop(UdpServer *udp)
{
    if (udp == NULL) {
        return;
    }

    udp->running = 0;
    if (udp->recv_started) {
        pthread_join(udp->recv_thread, NULL);
        udp->recv_started = 0;
    }
    if (udp->check_started) {
        pthread_join(udp->check_thread, NULL);
        udp->check_started = 0;
    }
    if (udp->fd >= 0) {
        close(udp->fd);
        udp->fd = -1;
    }
}
