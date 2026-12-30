#ifndef CHATROOM_BROADCAST_WORKER_H
#define CHATROOM_BROADCAST_WORKER_H

/*
 * 广播线程模块：消费广播队列，将群聊、私聊、上下线事件转换为协议行发送。
 */
void *broadcast_thread(void *arg);

#endif /* CHATROOM_BROADCAST_WORKER_H */
