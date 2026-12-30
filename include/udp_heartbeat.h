#ifndef CHATROOM_UDP_HEARTBEAT_H
#define CHATROOM_UDP_HEARTBEAT_H

#include <netinet/in.h>
#include <pthread.h>
#include <stdint.h>

#include "common.h"

/*
 * 客户端 UDP 心跳模块。
 * 登录成功后获取 session_id，创建独立 UDP Socket 与心跳线程，
 * 每隔 HEARTBEAT_INTERVAL_SEC (5 秒) 发送一次 HEARTBEAT|<session_id>。
 * 退出时通过 running 标志通知心跳线程结束并关闭 UDP Socket。
 */

typedef struct {
    int fd;                             /* 客户端 UDP Socket */
    struct sockaddr_in server_addr;     /* 服务器 UDP 地址 */
    char session_id[MAX_SESSION_ID_LEN];/* 登录成功分配的 session_id */
    pthread_t thread;                   /* UDP 心跳线程 */
    volatile int running;               /* 客户端心跳线程退出标志 */
    int started;
} UdpHeartbeat;

/* 创建 UDP Socket 与心跳线程，成功返回 ERR_OK */
int udp_heartbeat_start(UdpHeartbeat *heartbeat, const char *server_ip,
                        uint16_t udp_port, const char *session_id);

/* 设置退出标志，等待心跳线程结束并关闭 UDP Socket */
void udp_heartbeat_stop(UdpHeartbeat *heartbeat);

#endif /* CHATROOM_UDP_HEARTBEAT_H */
