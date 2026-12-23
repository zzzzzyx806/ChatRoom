#ifndef CHATROOM_CHAT_CORE_H
#define CHATROOM_CHAT_CORE_H

#include <stdint.h>

/*
 * 聊天室工作子进程核心（Phase 6）。
 * 由主进程 fork 出的子进程调用，负责初始化并运行聊天室服务：
 * TCP 服务、用户管理、消息队列、广播线程、日志线程等。
 * 返回 ERR_OK 表示正常退出，其他值表示异常退出。
 */
int chat_core(uint16_t port);

#endif /* CHATROOM_CHAT_CORE_H */
