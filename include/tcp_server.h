#ifndef CHATROOM_TCP_SERVER_H
#define CHATROOM_TCP_SERVER_H

#include <stdint.h>

/*
 * TCP 服务端生命周期编排入口。
 * 负责初始化客户端注册表、广播/日志队列、日志线程、广播线程、UDP 模块与 TCP 监听线程，
 * 并在 accept 循环退出后按顺序回收全部资源。
 */

/* 启动完整服务端运行周期，正常退出返回 ERR_OK，失败返回负错误码 */
int tcp_server_run(uint16_t port);

#endif /* CHATROOM_TCP_SERVER_H */
