#include "broadcast_worker.h"

#include <stdio.h>
#include <string.h>

#include "client_messaging.h"
#include "client_registry.h"
#include "message_queue.h"
#include "protocol.h"
#include "server_context.h"

static void broadcast_log_event(ServerContext *ctx, ChatMessageType type,
                                const char *sender, const char *receiver,
                                const char *content)
{
    if (ctx == NULL || ctx->log_queue == NULL) {
        return;
    }
    ChatMessage log_msg;
    chat_message_init(&log_msg, type, sender, receiver, content);
    message_queue_push(ctx->log_queue, &log_msg);
}

/*
 * 广播线程：从广播队列读取消息，识别目标后通过客户端消息模块发送。
 * 发送失败时写入日志队列，不影响其他消息继续发送。
 */
void *broadcast_thread(void *arg)
{
    ServerContext *ctx = (ServerContext *)arg;
    if (ctx == NULL || ctx->chat_queue == NULL || ctx->manager == NULL) {
        return NULL;
    }

    ChatMessage msg;
    char line[PROTO_MAX_LINE_LEN];

    while (message_queue_pop(ctx->chat_queue, &msg) == ERR_OK) {
        switch (msg.type) {
        case CHAT_MSG_GROUP:
            /* 群聊：广播给所有在线用户（含发送者） */
            snprintf(line, sizeof(line), "%s|%s|%s",
                     PROTO_RESP_MSG, msg.sender, msg.content);
            client_messaging_broadcast(ctx->manager, line, -1);
            break;

        case CHAT_MSG_PRIVATE: {
            /* 私聊：按接收者用户名查找目标用户并定向发送 */
            snprintf(line, sizeof(line), "%s|%s|%s",
                     PROTO_RESP_PRIVATE, msg.sender, msg.content);
            int rc = client_messaging_send_to_user(ctx->manager,
                                                   msg.receiver, line);
            if (rc != ERR_OK) {
                char detail[MAX_MSG_CONTENT_LEN];
                snprintf(detail, sizeof(detail),
                         "私聊发送失败: %s -> %s (%d)",
                         msg.sender, msg.receiver, rc);
                printf("[广播] %s\n", detail);
                broadcast_log_event(ctx, CHAT_MSG_SYSTEM,
                                    "server", msg.receiver, detail);
            }
            break;
        }

        case CHAT_MSG_LOGIN:
            /* 上线通知：广播给除新登录用户之外的所有在线用户 */
            snprintf(line, sizeof(line), "%s|%s_JOIN",
                     PROTO_RESP_NOTICE, msg.sender);
            client_messaging_broadcast_except_user(ctx->manager, line,
                                                   msg.sender);
            break;

        case CHAT_MSG_LOGOUT:
        case CHAT_MSG_LOGOUT_ABNORMAL:
            /* 下线/异常掉线通知：广播给剩余在线用户 */
            snprintf(line, sizeof(line), "%s|%s_LEAVE",
                     PROTO_RESP_NOTICE, msg.sender);
            client_messaging_broadcast(ctx->manager, line, -1);
            break;

        default:
            break;
        }
    }
    return NULL;
}
