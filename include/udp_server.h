#ifndef CHATROOM_UDP_SERVER_H
#define CHATROOM_UDP_SERVER_H

#include <pthread.h>
#include <stdint.h>

#include "server_context.h"

/*
 * 服务端 UDP 模块生命周期。
 * 负责创建并绑定 UDP Socket，启动 UDP 心跳接收线程与心跳检测线程，
 * 并在停止时回收线程与 Socket。线程实现见 udp_heartbeat_receiver.h 与 heartbeat_monitor.h。
 */

typedef struct {
    int fd;                         /* UDP Socket */
    uint16_t port;                  /* 监听端口 */
    ServerContext *server;          /* 共享上下文 */
    volatile int running;           /* 线程运行标志 */
    pthread_t recv_thread;          /* UDP 心跳接收线程 */
    pthread_t check_thread;         /* 心跳检测线程 */
    int recv_started;
    int check_started;
} UdpServer;

/* 初始化 UDP Socket、bind 端口并启动心跳接收线程与心跳检测线程 */
int udp_server_start(UdpServer *udp, ServerContext *server, uint16_t port);

/* 停止 UDP 线程、关闭 UDP Socket（在销毁共享队列/客户端注册表之前调用） */
void udp_server_stop(UdpServer *udp);

#endif /* CHATROOM_UDP_SERVER_H */
