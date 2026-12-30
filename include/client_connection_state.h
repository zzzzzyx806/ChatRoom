#ifndef CHATROOM_CLIENT_CONNECTION_STATE_H
#define CHATROOM_CLIENT_CONNECTION_STATE_H

#include <pthread.h>

/*
 * 客户端连接状态模块。
 * 使用互斥锁与条件变量在主线程和 TCP 接收线程之间同步连接状态，
 * 记录连接是否有效以及主线程是否已主动请求退出。
 */

typedef struct {
    pthread_mutex_t mutex;      /* 保护 connected / local_quit */
    pthread_cond_t cond;        /* 连接状态变化时唤醒等待线程 */
    int connected;              /* 与服务器的连接是否仍然有效 */
    int local_quit;             /* 主线程是否已主动请求退出 */
} ClientConnectionState;

/* 初始化状态对象，成功返回 ERR_OK */
int client_connection_state_init(ClientConnectionState *state);

/* 销毁互斥锁与条件变量 */
void client_connection_state_destroy(ClientConnectionState *state);

/* 查询连接是否仍然有效 */
int client_connection_state_is_connected(ClientConnectionState *state);

/* 查询主线程是否已主动请求退出 */
int client_connection_state_is_local_quit(ClientConnectionState *state);

/* 主线程即将发送主动退出请求时调用 */
void client_connection_state_mark_quit(ClientConnectionState *state);

/*
 * 接收线程发现连接结束（EOF、BYE 或接收错误）时标记断开并广播唤醒，
 * was_local_quit 非空时输出断开前是否已由主线程主动请求退出。
 */
void client_connection_state_mark_disconnected(ClientConnectionState *state,
                                               int *was_local_quit);

#endif /* CHATROOM_CLIENT_CONNECTION_STATE_H */
