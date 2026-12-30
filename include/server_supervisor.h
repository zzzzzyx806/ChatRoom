#ifndef CHATROOM_SERVER_SUPERVISOR_H
#define CHATROOM_SERVER_SUPERVISOR_H

#include <stdint.h>

/*
 * 主进程监督模块。
 * 负责 fork 工作子进程、waitpid 监控、异常退出自动重启与重启次数限制、
 * 停止信号处理与子进程回收，以及服务器生命周期日志记录。
 */

/* 运行主进程监督循环，返回进程退出码（EXIT_SUCCESS / EXIT_FAILURE） */
int server_supervisor_run(uint16_t port);

#endif /* CHATROOM_SERVER_SUPERVISOR_H */
