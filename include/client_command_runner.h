#ifndef CHATROOM_CLIENT_COMMAND_RUNNER_H
#define CHATROOM_CLIENT_COMMAND_RUNNER_H

#include "client_connection_state.h"
#include "client_transport.h"

/*
 * 客户端命令执行模块。
 * 解析并执行用户输入命令，完成参数校验、协议发送、本地提示与退出状态同步。
 */

typedef enum {
    CLIENT_RUN_CONTINUE = 0,        /* 继续交互循环 */
    CLIENT_RUN_EXIT_NORMAL,         /* 已成功发送 QUIT，正常退出 */
    CLIENT_RUN_EXIT_ABNORMAL        /* 发送失败或连接异常，异常退出 */
} ClientRunResult;

/* 执行一行用户输入，返回后续主循环动作 */
ClientRunResult client_command_run(ClientTransport *transport,
                                   ClientConnectionState *state,
                                   const char *input);

/* 主动发送 QUIT 并同步退出状态（用于 /quit 与标准输入 EOF） */
ClientRunResult client_command_request_quit(ClientTransport *transport,
                                            ClientConnectionState *state);

#endif /* CHATROOM_CLIENT_COMMAND_RUNNER_H */
