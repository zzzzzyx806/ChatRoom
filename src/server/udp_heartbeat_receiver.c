#include "udp_heartbeat_receiver.h"

#include <arpa/inet.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "client_heartbeat.h"
#include "common.h"
#include "protocol.h"
#include "udp_server.h"

/*
 * UDP 心跳接收线程：recvfrom() 接收 HEARTBEAT|<session_id>，
 * 验证 session_id 后更新最后心跳时间与客户端 UDP 地址并回复 HEARTBEAT_OK。
 */
void *udp_heartbeat_receiver_thread(void *arg)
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

        if (strncmp(buf, PROTO_CMD_HEARTBEAT "|", prefix_len) != 0 ||
            buf[prefix_len] == '\0') {
            printf("[UDP] 心跳格式非法，已忽略\n");
            continue;
        }

        const char *session_id = buf + prefix_len;
        int64_t now_ms = monotonic_now_ms();
        int rc = client_heartbeat_update(udp->server->manager,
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
