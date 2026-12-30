#include "client_command_runner.h"

#include <stdio.h>
#include <string.h>

#include "client_command_parser.h"
#include "common.h"
#include "protocol.h"
#include "terminal_output.h"

static void print_help(void)
{
    terminal_output_print("可用命令:");
    terminal_output_print("  /list                 查看在线用户");
    terminal_output_print("  /all <内容>           发送群聊消息");
    terminal_output_print("  /to <用户名> <内容>   发送私聊消息");
    terminal_output_print("  /quit                 退出聊天室");
    terminal_output_print("  /help                 显示帮助");
    terminal_output_print("兼容旧命令: 普通文本=群聊，MSG|<内容>，PRIVATE|<用户名>|<内容>，LIST，quit");
}

/* 构造并发送群聊消息；本地参数错误返回 ERR_INVALID_ARG 且不发送 */
static int send_group_message(ClientTransport *transport, const char *content)
{
    size_t content_len = strlen(content);
    if (content_len == 0) {
        terminal_output_print("[客户端] 用法: /all <内容>");
        return ERR_INVALID_ARG;
    }
    if (content_len >= MAX_MSG_CONTENT_LEN) {
        terminal_output_print("[客户端] 消息过长，群聊内容最多 %d 字节",
                              MAX_MSG_CONTENT_LEN - 1);
        return ERR_INVALID_ARG;
    }

    char frame[PROTO_MAX_LINE_LEN];
    int n = snprintf(frame, sizeof(frame), "%s|%s",
                     PROTO_CMD_MSG, content);
    if (n < 0 || (size_t)n >= sizeof(frame)) {
        terminal_output_print("[客户端] 消息过长，请缩短后重试");
        return ERR_INVALID_ARG;
    }
    return client_transport_send_line(transport, frame);
}

/* 构造并发送私聊消息；本地参数错误返回 ERR_INVALID_ARG 且不发送 */
static int send_private_message(ClientTransport *transport, const char *target,
                                const char *content)
{
    size_t target_len = strlen(target);
    if (target_len == 0) {
        terminal_output_print("[客户端] 用法: /to <用户名> <内容>");
        return ERR_INVALID_ARG;
    }
    if (target_len >= MAX_USERNAME_LEN) {
        terminal_output_print("[客户端] 目标用户名过长，最多 %d 个字符",
                              MAX_USERNAME_LEN - 1);
        return ERR_INVALID_ARG;
    }
    if (strchr(target, PROTO_FIELD_SEP) != NULL) {
        terminal_output_print("[客户端] 目标用户名不能包含 '|'");
        return ERR_INVALID_ARG;
    }
    size_t content_len = strlen(content);
    if (content_len == 0) {
        terminal_output_print("[客户端] 用法: /to <用户名> <内容>");
        return ERR_INVALID_ARG;
    }
    if (content_len >= MAX_MSG_CONTENT_LEN) {
        terminal_output_print("[客户端] 消息过长，私聊内容最多 %d 字节",
                              MAX_MSG_CONTENT_LEN - 1);
        return ERR_INVALID_ARG;
    }

    char frame[PROTO_MAX_LINE_LEN];
    int n = snprintf(frame, sizeof(frame), "%s|%s|%s",
                     PROTO_CMD_PRIVATE, target, content);
    if (n < 0 || (size_t)n >= sizeof(frame)) {
        terminal_output_print("[客户端] 消息过长，请缩短后重试");
        return ERR_INVALID_ARG;
    }

    int rc = client_transport_send_line(transport, frame);
    if (rc == ERR_OK) {
        /* 私聊成功时服务器不回包，本地显示发送回显 */
        terminal_output_print("[私聊 -> %s] %s", target, content);
    }
    return rc;
}

ClientRunResult client_command_request_quit(ClientTransport *transport,
                                            ClientConnectionState *state)
{
    int rc = client_transport_send_line(transport, PROTO_CMD_QUIT);
    if (rc == ERR_OK) {
        client_connection_state_mark_quit(state);
        return CLIENT_RUN_EXIT_NORMAL;
    }
    terminal_output_print("[客户端] 发送退出命令失败 (%d)，连接已断开", rc);
    client_transport_shutdown(transport);
    return CLIENT_RUN_EXIT_ABNORMAL;
}

ClientRunResult client_command_run(ClientTransport *transport,
                                   ClientConnectionState *state,
                                   const char *input)
{
    ClientCommand command;
    client_command_parse(input, &command);

    int rc = ERR_OK;
    switch (command.type) {
    case CLIENT_COMMAND_EMPTY:
        return CLIENT_RUN_CONTINUE;

    case CLIENT_COMMAND_HELP:
        print_help();
        return CLIENT_RUN_CONTINUE;

    case CLIENT_COMMAND_QUIT:
        return client_command_request_quit(transport, state);

    case CLIENT_COMMAND_LIST:
        rc = client_transport_send_line(transport, PROTO_CMD_LIST);
        break;

    case CLIENT_COMMAND_GROUP:
        rc = send_group_message(transport, command.content);
        if (rc == ERR_INVALID_ARG) {
            return CLIENT_RUN_CONTINUE;
        }
        break;

    case CLIENT_COMMAND_PRIVATE:
        if (command.status == CLIENT_PARSE_MISSING_ARGUMENT) {
            terminal_output_print("[客户端] 用法: /to <用户名> <内容>");
            return CLIENT_RUN_CONTINUE;
        }
        if (command.status == CLIENT_PARSE_TARGET_TOO_LONG) {
            terminal_output_print("[客户端] 目标用户名过长，最多 %d 个字符",
                                  MAX_USERNAME_LEN - 1);
            return CLIENT_RUN_CONTINUE;
        }
        rc = send_private_message(transport, command.target, command.content);
        if (rc == ERR_INVALID_ARG) {
            return CLIENT_RUN_CONTINUE;
        }
        break;

    case CLIENT_COMMAND_RAW_PROTOCOL:
        rc = client_transport_send_line(transport, command.raw_input);
        break;

    case CLIENT_COMMAND_UNKNOWN_SLASH:
        terminal_output_print("[客户端] 未知命令: %s，输入 /help 查看帮助",
                              command.raw_input);
        return CLIENT_RUN_CONTINUE;

    default:
        return CLIENT_RUN_CONTINUE;
    }

    if (rc != ERR_OK) {
        terminal_output_print("[客户端] 发送失败 (%d)，连接已断开", rc);
        client_transport_shutdown(transport);
        return CLIENT_RUN_EXIT_ABNORMAL;
    }
    return CLIENT_RUN_CONTINUE;
}
