#ifndef CHATROOM_TCP_RECEIVER_H
#define CHATROOM_TCP_RECEIVER_H

#include "client_connection_state.h"
#include "client_transport.h"

/*
 * 客户端 TCP 接收线程模块。
 * 异步读取服务器推送消息并显示；收到 EOF、BYE 或错误时同步连接状态并退出。
 */

typedef struct {
    ClientTransport *transport;         /* TCP 传输对象 */
    ClientConnectionState *state;       /* 线程共享连接状态 */
} TcpReceiverContext;

/* TCP 接收线程入口，参数为 TcpReceiverContext* */
void *tcp_receiver_thread(void *arg);

#endif /* CHATROOM_TCP_RECEIVER_H */
