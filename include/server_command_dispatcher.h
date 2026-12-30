#ifndef CHATROOM_SERVER_COMMAND_DISPATCHER_H
#define CHATROOM_SERVER_COMMAND_DISPATCHER_H

#include "server_context.h"

/*
 * 已登录用户命令分发模块。
 * 负责解析 LIST / MSG / PRIVATE 等业务命令，直接回复查询请求，
 * 并将聊天消息写入广播队列与日志队列。
 */

/*
 * 处理一条已登录用户的协议行。
 * 返回值：ERR_OK 表示处理完成（连接可继续）；
 *         其他负值表示向客户端回复失败，会话线程应断开连接。
 */
int server_command_dispatch(ServerContext *ctx, int client_fd,
                            const char *username, const char *line);

#endif /* CHATROOM_SERVER_COMMAND_DISPATCHER_H */
