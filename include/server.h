#ifndef CHATROOM_SERVER_H
#define CHATROOM_SERVER_H

#include "client_manager.h"
#include "message_queue.h"

/*
 * 服务端共享上下文（Phase 5）。
 * 客户端处理线程、广播线程与日志线程通过该上下文访问共享资源。
 */
typedef struct {
    ClientManager *manager;     /* 线程安全用户管理器 */
    MessageQueue *chat_queue;   /* 广播消息队列 */
    MessageQueue *log_queue;    /* 日志消息队列 */
} ServerContext;

/* 广播线程入口：从 chat_queue 读取消息，查找目标用户并发送 */
void *broadcast_thread(void *arg);

#endif /* CHATROOM_SERVER_H */
