#include "udp_heartbeat.h"

#include <arpa/inet.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "protocol.h"
#include "terminal_output.h"

/* 以 100ms 为步长等待，便于客户端退出标志置 0 后快速结束线程 */
static int heartbeat_wait(UdpHeartbeat *heartbeat, int seconds)
{
    int slices = seconds * 10;
    for (int i = 0; i < slices; i++) {
        if (!heartbeat->running) {
            return 0;
        }
        struct timespec ts;
        ts.tv_sec = 0;
        ts.tv_nsec = 100L * 1000 * 1000;
        nanosleep(&ts, NULL);
    }
    return heartbeat->running ? 1 : 0;
}

static void *heartbeat_thread(void *arg)
{
    UdpHeartbeat *heartbeat = (UdpHeartbeat *)arg;
    char msg[MAX_SESSION_ID_LEN + 32];

    /* 先立即发送一次心跳，之后每 5 秒发送一次 */
    while (heartbeat->running) {
        int n = snprintf(msg, sizeof(msg), "%s|%s",
                         PROTO_CMD_HEARTBEAT, heartbeat->session_id);
        if (n > 0 && (size_t)n < sizeof(msg)) {
            ssize_t sent = sendto(heartbeat->fd, msg, (size_t)n, 0,
                                  (struct sockaddr *)&heartbeat->server_addr,
                                  sizeof(heartbeat->server_addr));
            if (sent < 0 && errno != EINTR && heartbeat->running) {
                terminal_output_print("[心跳] 发送失败: %s", strerror(errno));
            }
        }

        if (!heartbeat_wait(heartbeat, HEARTBEAT_INTERVAL_SEC)) {
            break;
        }
    }
    return NULL;
}

int udp_heartbeat_start(UdpHeartbeat *heartbeat, const char *server_ip,
                        uint16_t udp_port, const char *session_id)
{
    if (heartbeat == NULL || server_ip == NULL || session_id == NULL ||
        session_id[0] == '\0' ||
        strlen(session_id) >= MAX_SESSION_ID_LEN) {
        return ERR_INVALID_ARG;
    }

    memset(heartbeat, 0, sizeof(*heartbeat));
    heartbeat->fd = -1;
    snprintf(heartbeat->session_id, sizeof(heartbeat->session_id),
             "%s", session_id);

    heartbeat->fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (heartbeat->fd < 0) {
        perror("udp socket");
        return ERR_SOCKET;
    }

    heartbeat->server_addr.sin_family = AF_INET;
    heartbeat->server_addr.sin_port = htons(udp_port);
    if (inet_pton(AF_INET, server_ip,
                  &heartbeat->server_addr.sin_addr) != 1) {
        fprintf(stderr, "无效服务器地址: %s\n", server_ip);
        close(heartbeat->fd);
        heartbeat->fd = -1;
        return ERR_INVALID_ARG;
    }

    heartbeat->running = 1;
    int rc = pthread_create(&heartbeat->thread, NULL,
                            heartbeat_thread, heartbeat);
    if (rc != 0) {
        fprintf(stderr, "pthread_create(udp heartbeat) 失败: %s\n",
                strerror(rc));
        close(heartbeat->fd);
        heartbeat->fd = -1;
        heartbeat->running = 0;
        return ERR_THREAD;
    }
    heartbeat->started = 1;
    return ERR_OK;
}

void udp_heartbeat_stop(UdpHeartbeat *heartbeat)
{
    if (heartbeat == NULL || !heartbeat->started) {
        return;
    }

    heartbeat->running = 0;                 /* 设置客户端退出标志 */
    pthread_join(heartbeat->thread, NULL);
    if (heartbeat->fd >= 0) {
        close(heartbeat->fd);               /* 关闭 UDP Socket */
        heartbeat->fd = -1;
    }
    heartbeat->started = 0;
}
