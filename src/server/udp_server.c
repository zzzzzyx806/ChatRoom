#include "udp_server.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "client_manager.h"
#include "common.h"
#include "message_queue.h"
#include "protocol.h"

/* 以 100ms 为步长休眠，便于 running 置 0 后快速退出 */
static void sleep_check_stop(UdpServer *udp, int total_ms)
{
    int elapsed = 0;
    while (udp->running && elapsed < total_ms) {
        int step = total_ms - elapsed;
        if (step > 100) {
            step = 100;
        }
        struct timespec ts;
        ts.tv_sec = 0;
        ts.tv_nsec = (long)step * 1000 * 1000;
        nanosleep(&ts, NULL);
        elapsed += step;
    }
}

/*
 * UDP 接收线程：recvfrom() 接收心跳消息
 * 格式：HEARTBEAT|<session_id>
 */
static void *udp_recv_thread(void *arg)
{
    UdpServer *udp = (UdpServer *)arg;
    char buf[PROTO_MAX_LINE_LEN];
    const size_t prefix_len = sizeof(PROTO_CMD_HEARTBEAT "|") - 1;

    while (udp->running) {
        struct pollfd pfd;
        pfd.fd = udp->fd;
        pfd.events = POLLIN;
        pfd.revents = 0;

        int pr = poll(&pfd, 1, 200);
        if (pr < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("poll udp");
            break;
        }
        if (pr == 0) {
            continue;
        }

        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        ssize_t n = recvfrom(udp->fd, buf, sizeof(buf) - 1, 0,
                             (struct sockaddr *)&from, &from_len);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (udp->running) {
                perror("recvfrom");
            }
            continue;
        }
        buf[n] = '\0';
        while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) {
            buf[--n] = '\0';
        }

        char from_ip[INET_ADDRSTRLEN];
        if (inet_ntop(AF_INET, &from.sin_addr, from_ip, sizeof(from_ip)) == NULL) {
            snprintf(from_ip, sizeof(from_ip), "unknown");
        }
        unsigned int from_port = (unsigned int)ntohs(from.sin_port);
        printf("[UDP] 收到心跳: %s:%u -> %s\n", from_ip, from_port, buf);

        /* 解析心跳消息并验证格式 */
        if (strncmp(buf, PROTO_CMD_HEARTBEAT "|", prefix_len) != 0 ||
            buf[prefix_len] == '\0') {
            printf("[UDP] 心跳格式非法，已忽略\n");
            continue;
        }

        /* 验证 session_id，更新最后心跳时间并保存客户端 UDP 地址 */
        const char *session_id = buf + prefix_len;
        int64_t now_ms = monotonic_now_ms();
        int rc = client_manager_update_heartbeat(udp->server->manager,
                                                 session_id, &from, now_ms);
        if (rc == ERR_OK) {
            printf("[UDP] session_id 验证成功，更新心跳并保存 UDP 地址 %s:%u\n",
                   from_ip, from_port);
            const char *ack = PROTO_RESP_HEARTBEAT_OK;
            if (sendto(udp->fd, ack, strlen(ack), 0,
                       (struct sockaddr *)&from, from_len) < 0) {
                perror("sendto heartbeat ack");
            }
        } else {
            printf("[UDP] session_id 验证失败 (%d)，忽略心跳\n", rc);
        }
    }
    return NULL;
}

/*
 * 心跳检测线程：每 2 秒检查在线用户心跳时间，
 * 超过 15 秒标记疑似掉线，超过 25 秒（15 + 10 秒宽限期）确认离线。
 */
static void *udp_heartbeat_check_thread(void *arg)
{
    UdpServer *udp = (UdpServer *)arg;
    HeartbeatEvent events[MAX_CLIENTS];

    while (udp->running) {
        sleep_check_stop(udp, HEARTBEAT_CHECK_INTERVAL_SEC * 1000);
        if (!udp->running) {
            break;
        }

        int64_t now_ms = monotonic_now_ms();
        if (now_ms < 0) {
            fprintf(stderr, "[心跳检测] 获取 CLOCK_MONOTONIC 失败\n");
            continue;
        }

        int count = client_manager_check_heartbeats(udp->server->manager,
                                                    now_ms, events,
                                                    MAX_CLIENTS);
        for (int i = 0; i < count; i++) {
            HeartbeatEvent *ev = &events[i];
            if (ev->is_offline) {
                printf("[心跳检测] 用户 %s 超过 %d+%d 秒未心跳，确认离线并清理用户\n",
                       ev->username, HEARTBEAT_TIMEOUT_SEC,
                       HEARTBEAT_GRACE_SEC);
                /* 将异常掉线事件放入广播队列与日志队列，通知其他在线用户并记录日志 */
                ChatMessage msg;
                chat_message_init(&msg, CHAT_MSG_LOGOUT_ABNORMAL,
                                  ev->username, "", "");
                message_queue_push(udp->server->log_queue, &msg);
                message_queue_push(udp->server->chat_queue, &msg);
            } else {
                printf("[心跳检测] 用户 %s 超过 %d 秒未心跳，标记为疑似掉线（宽限期 %d 秒）\n",
                       ev->username, HEARTBEAT_TIMEOUT_SEC,
                       HEARTBEAT_GRACE_SEC);
                char detail[MAX_MSG_CONTENT_LEN];
                snprintf(detail, sizeof(detail),
                         "用户 %s 超过 %d 秒未心跳，标记为疑似掉线",
                         ev->username, HEARTBEAT_TIMEOUT_SEC);
                ChatMessage log_msg;
                chat_message_init(&log_msg, CHAT_MSG_SYSTEM,
                                  "server", "", detail);
                message_queue_push(udp->server->log_queue, &log_msg);
            }
        }
    }
    return NULL;
}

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

    int rc = pthread_create(&udp->recv_thread, NULL, udp_recv_thread, udp);
    if (rc != 0) {
        fprintf(stderr, "pthread_create(udp recv) 失败: %s\n", strerror(rc));
        close(fd);
        udp->fd = -1;
        udp->running = 0;
        return ERR_THREAD;
    }
    udp->recv_started = 1;

    rc = pthread_create(&udp->check_thread, NULL,
                        udp_heartbeat_check_thread, udp);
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
