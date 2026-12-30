#include "heartbeat_monitor.h"

#include <stdio.h>
#include <time.h>

#include "client_heartbeat.h"
#include "common.h"
#include "message_queue.h"
#include "udp_server.h"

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
 * 心跳检测线程：每 2 秒检查在线用户心跳时间，
 * 超过 15 秒标记疑似掉线，超过 25 秒（15 + 10 秒宽限期）确认离线。
 */
void *heartbeat_monitor_thread(void *arg)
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

        int count = client_heartbeat_check(udp->server->manager,
                                           now_ms, events, MAX_CLIENTS);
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
