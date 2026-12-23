#ifndef CHATROOM_UDP_SERVER_H
#define CHATROOM_UDP_SERVER_H

#include <pthread.h>
#include <stdint.h>

#include "server.h"

/*
 * 服务端 UDP 模块（Phase 7）。
 * 负责：
 *   - 创建并绑定 UDP Socket（默认 UDP_PORT=9001）
 *   - UDP 心跳接收线程：recvfrom() 接收 HEARTBEAT|<session_id>，
 *     解析并验证 session_id，更新最后心跳时间与客户端 UDP 地址
 *   - 心跳检测线程：基于 CLOCK_MONOTONIC 每 2 秒检查在线用户，
 *     超过 15 秒标记疑似掉线，再宽限 10 秒仍无心跳则确认离线并清理用户
 */

typedef struct {
    int fd;                         /* UDP Socket */
    uint16_t port;                  /* 监听端口 */
    ServerContext *server;          /* 共享上下文 */
    volatile int running;           /* 线程运行标志 */
    pthread_t recv_thread;          /* UDP 接收线程 */
    pthread_t check_thread;         /* 心跳检测线程 */
    int recv_started;
    int check_started;
} UdpServer;

/* 初始化 UDP Socket、bind 端口并启动接收线程与心跳检测线程 */
int udp_server_start(UdpServer *udp, ServerContext *server, uint16_t port);

/* 停止 UDP 线程、关闭 UDP Socket（在销毁共享队列/用户管理器之前调用） */
void udp_server_stop(UdpServer *udp);

#endif /* CHATROOM_UDP_SERVER_H */
