#ifndef CHATROOM_SERVER_CONTEXT_H
#define CHATROOM_SERVER_CONTEXT_H

#include "client_registry.h"
#include "message_queue.h"

/*
 * 服务端共享上下文。
 * 客户端会话线程、心跳检测线程、广播线程与日志线程通过该上下文访问共享资源。
 */
typedef struct {
    ClientManager *manager;     /* 线程安全客户端注册表 */
    MessageQueue *chat_queue;   /* 广播消息队列 */
    MessageQueue *log_queue;    /* 日志消息队列 */
} ServerContext;

#endif /* CHATROOM_SERVER_CONTEXT_H */
