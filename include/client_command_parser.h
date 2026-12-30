#ifndef CHATROOM_CLIENT_COMMAND_PARSER_H
#define CHATROOM_CLIENT_COMMAND_PARSER_H

#include "common.h"

/*
 * 客户端命令解析模块。
 * 纯解析输入行，不进行网络发送或终端输出，将 /list、/all、/to、/quit、/help
 * 以及兼容旧命令识别为结构化命令。
 */

typedef enum {
    CLIENT_COMMAND_EMPTY = 0,
    CLIENT_COMMAND_HELP,
    CLIENT_COMMAND_QUIT,
    CLIENT_COMMAND_LIST,
    CLIENT_COMMAND_GROUP,
    CLIENT_COMMAND_PRIVATE,
    CLIENT_COMMAND_RAW_PROTOCOL,
    CLIENT_COMMAND_UNKNOWN_SLASH
} ClientCommandType;

typedef enum {
    CLIENT_PARSE_OK = 0,
    CLIENT_PARSE_MISSING_ARGUMENT,
    CLIENT_PARSE_TARGET_TOO_LONG
} ClientCommandParseStatus;

typedef struct {
    ClientCommandType type;
    ClientCommandParseStatus status;
    const char *raw_input;              /* 原始输入行（用于未知命令提示或原样发送） */
    const char *content;                /* 群聊/私聊内容（指向输入缓冲区） */
    char target[MAX_USERNAME_LEN];      /* 私聊目标用户名 */
} ClientCommand;

/*
 * 解析一行已去除换行的输入。
 * input 非空时按命令规则填充 command；不修改输入内容。
 */
void client_command_parse(const char *input, ClientCommand *command);

#endif /* CHATROOM_CLIENT_COMMAND_PARSER_H */
