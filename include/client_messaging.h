#ifndef CHATROOM_CLIENT_MESSAGING_H
#define CHATROOM_CLIENT_MESSAGING_H

#include "client_registry.h"

/*
 * 客户端消息发送模块。
 * 基于客户端注册表定位目标连接，并在每个连接的 send_mutex 保护下发送协议行，
 * 保证多线程并发发送时不会出现消息交错。
 */

/*
 * 向指定用户名的在线用户发送一行消息（内部加锁）。
 * 返回值：ERR_OK / ERR_USER_NOT_FOUND / ERR_SEND 等。
 */
int client_messaging_send_to_user(ClientManager *manager,
                                  const char *username, const char *line);

/*
 * 向指定 TCP 连接发送一行消息（已登录用户在 send_mutex 保护下发，
 * 未登录连接直接发送）。用于客户端处理线程回复自身请求。
 */
int client_messaging_send_to_fd(ClientManager *manager,
                                int client_fd, const char *line);

/*
 * 向所有在线用户广播一行消息；exclude_fd >= 0 时跳过该连接。
 * 返回 ERR_OK。
 */
int client_messaging_broadcast(ClientManager *manager,
                               const char *line, int exclude_fd);

/* 向除指定用户名外的所有在线用户广播一行消息（用于上线通知） */
int client_messaging_broadcast_except_user(ClientManager *manager,
                                           const char *line,
                                           const char *exclude_username);

#endif /* CHATROOM_CLIENT_MESSAGING_H */
