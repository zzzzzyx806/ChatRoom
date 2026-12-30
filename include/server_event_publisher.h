#ifndef CHATROOM_SERVER_EVENT_PUBLISHER_H
#define CHATROOM_SERVER_EVENT_PUBLISHER_H

#include "message_queue.h"
#include "server_context.h"

/*
 * 服务端事件发布模块：将同一条聊天/生命周期事件同时写入日志队列与广播队列，
 * 由日志线程与广播线程异步消费。
 */
void server_event_publish(ServerContext *ctx, const ChatMessage *msg);

#endif /* CHATROOM_SERVER_EVENT_PUBLISHER_H */
