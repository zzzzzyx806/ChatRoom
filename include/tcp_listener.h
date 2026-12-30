#ifndef CHATROOM_TCP_LISTENER_H
#define CHATROOM_TCP_LISTENER_H

#include <stdint.h>

#include "server_context.h"

/*
 * TCP 监听模块：创建监听 Socket，循环 accept 并按连接上限分发客户端会话线程。
 */

typedef struct {
    int listen_fd;              /* TCP 监听 Socket */
    ServerContext *server;      /* 共享上下文 */
    int result;                 /* accept 循环退出结果 */
} TcpListener;

/*
 * 创建 TCP 监听 Socket：socket -> SO_REUSEADDR -> bind -> listen。
 * 成功返回监听文件描述符（>= 0），失败返回负的错误码。
 */
int tcp_listener_socket_create(uint16_t port);

/* accept 循环线程入口，参数为 TcpListener* */
void *tcp_listener_accept_loop(void *arg);

#endif /* CHATROOM_TCP_LISTENER_H */
