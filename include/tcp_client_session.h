#ifndef CHATROOM_TCP_CLIENT_SESSION_H
#define CHATROOM_TCP_CLIENT_SESSION_H

#include <netinet/in.h>

#include "server_context.h"

/*
 * TCP 客户端会话模块。
 * 每个已接受连接对应一个 detach 的会话线程，负责连接登录握手、请求读取、
 * 已登录命令分发，以及断开后的用户注销与连接资源回收。
 */

/*
 * 启动客户端会话线程。
 * 成功时由会话线程接管 client_fd 以及 accept 阶段已获取的连接计数配额；
 * 失败时本函数负责关闭 client_fd 并释放连接计数。
 * 返回值：ERR_OK / 负错误码。
 */
int tcp_client_session_start(ServerContext *ctx, int client_fd,
                             const struct sockaddr_in *addr);

#endif /* CHATROOM_TCP_CLIENT_SESSION_H */
