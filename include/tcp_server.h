#ifndef CHATROOM_TCP_SERVER_H
#define CHATROOM_TCP_SERVER_H

#include <netinet/in.h>
#include <stdint.h>

#include "server.h"

/*
 * TCP 服务端接口（Phase 5：消息队列与线程同步）。
 */

/* 客户端处理线程参数：accept 成功后由监听线程动态分配，线程结束时释放 */
typedef struct {
    int client_fd;              /* 客户端 TCP Socket */
    struct sockaddr_in addr;    /* 客户端地址信息 */
    ServerContext *ctx;         /* 共享上下文：用户管理器、广播队列、日志队列 */
} ClientArg;

/*
 * 创建 TCP 监听 Socket：socket -> SO_REUSEADDR -> bind -> listen。
 * 成功返回监听文件描述符（>= 0），失败返回负的错误码。
 */
int tcp_server_create_listener(uint16_t port);

/*
 * 启动 TCP 服务：初始化用户管理器、广播队列、日志队列，
 * 创建广播线程、日志线程与 TCP 监听线程；
 * 监听线程为每个客户端连接创建独立的客户端处理线程。
 * 正常退出返回 ERR_OK，失败返回负的错误码。
 */
int tcp_server_run(uint16_t port);

#endif /* CHATROOM_TCP_SERVER_H */
