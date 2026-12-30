#include "server_command_dispatcher.h"

#include <stdio.h>
#include <string.h>

#include "client_messaging.h"
#include "client_registry.h"
#include "protocol.h"
#include "server_event_publisher.h"

static int reply_to_client(ClientManager *manager, int client_fd,
                           const char *line)
{
    return client_messaging_send_to_fd(manager, client_fd, line);
}

/* 在线用户列表查询（直接回复请求者，不经过广播队列） */
static int handle_list_command(ServerContext *ctx, int client_fd)
{
    char users[PROTO_MAX_LINE_LEN];
    if (client_registry_build_userlist(ctx->manager, users,
                                       sizeof(users)) != ERR_OK) {
        users[0] = '\0';
    }
    char reply[PROTO_MAX_LINE_LEN + 64];
    snprintf(reply, sizeof(reply), "%s|%s", PROTO_RESP_USERLIST, users);
    return reply_to_client(ctx->manager, client_fd, reply);
}

/* 群聊消息：MSG|<内容> -> 写入广播队列与日志队列 */
static int handle_group_command(ServerContext *ctx, int client_fd,
                                const char *username, const char *line)
{
    if (strncmp(line, PROTO_CMD_MSG "|",
                sizeof(PROTO_CMD_MSG "|") - 1) == 0) {
        const char *content = line + sizeof(PROTO_CMD_MSG "|") - 1;
        if (content[0] == '\0') {
            return reply_to_client(ctx->manager, client_fd,
                                   PROTO_RESP_ERROR "|INVALID_FORMAT");
        }
        if (strlen(content) >= MAX_MSG_CONTENT_LEN) {
            return reply_to_client(ctx->manager, client_fd,
                                   PROTO_RESP_ERROR "|MESSAGE_TOO_LONG");
        }
        ChatMessage msg;
        chat_message_init(&msg, CHAT_MSG_GROUP, username, "", content);
        server_event_publish(ctx, &msg);
        return ERR_OK;
    }

    /* 裸 MSG 缺少内容字段 */
    return reply_to_client(ctx->manager, client_fd,
                           PROTO_RESP_ERROR "|INVALID_FORMAT");
}

/* 私聊消息：PRIVATE|<目标>|<内容> -> 检查目标后写入广播队列与日志队列 */
static int handle_private_command(ServerContext *ctx, int client_fd,
                                  const char *username, const char *line)
{
    const char *rest = line + sizeof(PROTO_CMD_PRIVATE "|") - 1;
    const char *sep = strchr(rest, PROTO_FIELD_SEP);
    if (sep == NULL || sep == rest || sep[1] == '\0') {
        return reply_to_client(ctx->manager, client_fd,
                               PROTO_RESP_ERROR "|INVALID_FORMAT");
    }

    size_t target_len = (size_t)(sep - rest);
    if (target_len >= MAX_USERNAME_LEN) {
        return reply_to_client(ctx->manager, client_fd,
                               PROTO_RESP_ERROR "|USER_NOT_FOUND");
    }

    char target[MAX_USERNAME_LEN];
    memcpy(target, rest, target_len);
    target[target_len] = '\0';

    const char *content = sep + 1;
    if (strlen(content) >= MAX_MSG_CONTENT_LEN) {
        return reply_to_client(ctx->manager, client_fd,
                               PROTO_RESP_ERROR "|MESSAGE_TOO_LONG");
    }
    if (!client_registry_has_user(ctx->manager, target)) {
        return reply_to_client(ctx->manager, client_fd,
                               PROTO_RESP_ERROR "|USER_NOT_FOUND");
    }

    ChatMessage msg;
    chat_message_init(&msg, CHAT_MSG_PRIVATE, username, target, content);
    server_event_publish(ctx, &msg);
    return ERR_OK;
}

int server_command_dispatch(ServerContext *ctx, int client_fd,
                            const char *username, const char *line)
{
    if (ctx == NULL || username == NULL || line == NULL) {
        return ERR_INVALID_ARG;
    }

    if (strcmp(line, PROTO_CMD_LIST) == 0) {
        return handle_list_command(ctx, client_fd);
    }

    if (strncmp(line, PROTO_CMD_MSG "|",
                sizeof(PROTO_CMD_MSG "|") - 1) == 0 ||
        strcmp(line, PROTO_CMD_MSG) == 0) {
        return handle_group_command(ctx, client_fd, username, line);
    }

    if (strncmp(line, PROTO_CMD_PRIVATE "|",
                sizeof(PROTO_CMD_PRIVATE "|") - 1) == 0) {
        return handle_private_command(ctx, client_fd, username, line);
    }

    /* 非法/未知消息统一回复错误，不影响连接继续使用 */
    return reply_to_client(ctx->manager, client_fd,
                           PROTO_RESP_ERROR "|UNKNOWN_COMMAND");
}
