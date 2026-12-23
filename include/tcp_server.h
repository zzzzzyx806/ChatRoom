#ifndef CHATROOM_TCP_SERVER_H
#define CHATROOM_TCP_SERVER_H

#include <stdint.h>

/*
 * TCP 服务端基础接口（Phase 2）。
 */

/*
 * 创建 TCP 监听 Socket：socket -> SO_REUSEADDR -> bind -> listen。
 * 成功返回监听文件描述符（>= 0），失败返回负的错误码。
 */
int tcp_server_create_listener(uint16_t port);

/*
 * 启动 TCP 服务主循环：循环 accept 客户端并处理其消息（Phase 2 为单线程顺序处理）。
 * 正常退出返回 ERR_OK，失败返回负的错误码。
 */
int tcp_server_run(uint16_t port);

#endif /* CHATROOM_TCP_SERVER_H */
