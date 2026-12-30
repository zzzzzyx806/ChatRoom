#include "client_command_parser.h"

#include <string.h>

static int is_token_boundary(char ch)
{
    return ch == '\0' || ch == ' ' || ch == '\t';
}

static void skip_blanks(const char **cursor)
{
    while (**cursor == ' ' || **cursor == '\t') {
        (*cursor)++;
    }
}

static void parse_private_command(const char *input, ClientCommand *command)
{
    command->type = CLIENT_COMMAND_PRIVATE;

    const char *cursor = input + 3;
    skip_blanks(&cursor);
    const char *target = cursor;
    while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t') {
        cursor++;
    }
    size_t target_len = (size_t)(cursor - target);
    skip_blanks(&cursor);
    command->content = cursor;

    if (target_len == 0 || *command->content == '\0') {
        command->status = CLIENT_PARSE_MISSING_ARGUMENT;
        return;
    }
    if (target_len >= MAX_USERNAME_LEN) {
        command->status = CLIENT_PARSE_TARGET_TOO_LONG;
        return;
    }

    memcpy(command->target, target, target_len);
    command->target[target_len] = '\0';
    command->status = CLIENT_PARSE_OK;
}

void client_command_parse(const char *input, ClientCommand *command)
{
    if (command == NULL) {
        return;
    }
    memset(command, 0, sizeof(*command));
    command->raw_input = input;
    command->content = "";
    command->status = CLIENT_PARSE_OK;

    if (input == NULL || input[0] == '\0') {
        command->type = CLIENT_COMMAND_EMPTY;
        return;
    }

    if (strcmp(input, "/help") == 0) {
        command->type = CLIENT_COMMAND_HELP;
        return;
    }

    if (strcmp(input, "/quit") == 0 || strcmp(input, "quit") == 0 ||
        strcmp(input, "QUIT") == 0) {
        command->type = CLIENT_COMMAND_QUIT;
        return;
    }

    if (strcmp(input, "/list") == 0 || strcmp(input, "LIST") == 0 ||
        strcmp(input, "list") == 0) {
        command->type = CLIENT_COMMAND_LIST;
        return;
    }

    if (strncmp(input, "/all", 4) == 0 && is_token_boundary(input[4])) {
        command->type = CLIENT_COMMAND_GROUP;
        const char *content = input + 4;
        skip_blanks(&content);
        command->content = content;
        return;
    }

    if (strncmp(input, "/to", 3) == 0 && is_token_boundary(input[3])) {
        parse_private_command(input, command);
        return;
    }

    if (input[0] == '/') {
        command->type = CLIENT_COMMAND_UNKNOWN_SLASH;
        return;
    }

    if (strncmp(input, "MSG|", sizeof("MSG|") - 1) == 0 ||
        strncmp(input, "PRIVATE|", sizeof("PRIVATE|") - 1) == 0) {
        /* 兼容旧协议命令，原样发送 */
        command->type = CLIENT_COMMAND_RAW_PROTOCOL;
        command->content = input;
        return;
    }

    /* 普通文本默认作为群聊消息发送 */
    command->type = CLIENT_COMMAND_GROUP;
    command->content = input;
}
