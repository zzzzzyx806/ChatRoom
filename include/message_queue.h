#ifndef CHATROOM_MESSAGE_QUEUE_H
#define CHATROOM_MESSAGE_QUEUE_H

#include <pthread.h>
#include <time.h>

#include "common.h"

/*
 * 消息队列模块（Phase 5）。
 * ChatMessage 同时用于广播队列与日志队列：
 *   - 广播队列：GROUP / PRIVATE / LOGIN / LOGOUT，由广播线程消费
 *   - 日志队列：GROUP / PRIVATE / LOGIN / LOGOUT / SYSTEM，由日志线程消费
 * MessageQueue 为容量 MSG_QUEUE_SIZE 的循环队列，使用互斥锁与条件变量同步。
 */

typedef enum {
    CHAT_MSG_GROUP = 1,         /* 群聊消息 */
    CHAT_MSG_PRIVATE,           /* 私聊消息 */
    CHAT_MSG_LOGIN,             /* 用户上线 */
    CHAT_MSG_LOGOUT,            /* 用户正常下线 */
    CHAT_MSG_LOGOUT_ABNORMAL,   /* 用户异常掉线（心跳超时/连接异常断开） */
    CHAT_MSG_SYSTEM             /* 系统事件（发送失败等日志） */
} ChatMessageType;

typedef struct {
    ChatMessageType type;
    char sender[MAX_USERNAME_LEN];
    char receiver[MAX_USERNAME_LEN];      /* 私聊接收者；广播消息为空 */
    char content[MAX_MSG_CONTENT_LEN];
    time_t timestamp;
} ChatMessage;

typedef struct {
    ChatMessage items[MSG_QUEUE_SIZE];
    int head;                           /* 队头下标（读位置） */
    int tail;                           /* 队尾下标（写位置） */
    int count;                          /* 当前元素个数 */
    int shutdown;                       /* 退出标志：置位后唤醒所有等待者 */
    pthread_mutex_t mutex;              /* 保护队列 */
    pthread_cond_t not_empty;           /* 消费者等待条件 */
    pthread_cond_t not_full;            /* 生产者等待条件 */
} MessageQueue;

/* 初始化消息内容、时间戳 */
void chat_message_init(ChatMessage *msg, ChatMessageType type,
                       const char *sender, const char *receiver,
                       const char *content);

/* 初始化循环队列，成功返回 ERR_OK */
int message_queue_init(MessageQueue *queue);

/*
 * 入队：队列满时阻塞等待 not_full；队列已关闭时返回 ERR_SHUTDOWN。
 * 成功入队后使用 pthread_cond_signal 唤醒消费者。
 */
int message_queue_push(MessageQueue *queue, const ChatMessage *msg);

/*
 * 出队：队列空时阻塞等待 not_empty；队列关闭且已取空时返回 ERR_SHUTDOWN。
 * 成功出队后使用 pthread_cond_signal 唤醒生产者。
 */
int message_queue_pop(MessageQueue *queue, ChatMessage *msg);

/*
 * 关闭队列：设置 shutdown 标志并用 pthread_cond_broadcast 唤醒全部
 * 阻塞在 not_empty / not_full 上的线程，用于退出回收。
 */
void message_queue_shutdown(MessageQueue *queue);

/* 销毁同步对象（须在所有生产者/消费者线程退出后调用） */
void message_queue_destroy(MessageQueue *queue);

/* 查询当前队列元素个数 */
int message_queue_size(MessageQueue *queue);

#endif /* CHATROOM_MESSAGE_QUEUE_H */
