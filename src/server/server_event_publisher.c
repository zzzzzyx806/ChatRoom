#include "server_event_publisher.h"

void server_event_publish(ServerContext *ctx, const ChatMessage *msg)
{
    if (ctx == NULL || msg == NULL) {
        return;
    }
    message_queue_push(ctx->log_queue, msg);
    message_queue_push(ctx->chat_queue, msg);
}
