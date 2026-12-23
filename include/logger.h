#ifndef CHATROOM_LOGGER_H
#define CHATROOM_LOGGER_H

#include <pthread.h>
#include <stdio.h>

#include "message_queue.h"

/*
 * 日志线程模块（Phase 5）。
 * 日志线程从日志队列读取事件，按行写入日志文件：
 *   - 聊天记录（群聊/私聊）
 *   - 用户上线记录
 *   - 用户下线记录
 *   - 系统事件（发送失败等）
 */

#define LOG_FILE_PATH "logs/chatroom.log"

typedef struct {
    MessageQueue *queue;    /* 指向外部管理的日志队列 */
    char path[256];         /* 日志文件路径 */
    FILE *file;             /* 日志文件句柄（仅日志线程写入） */
    pthread_t thread;
    int started;            /* 日志线程是否已启动 */
} Logger;

/*
 * 启动日志线程：创建日志目录、以追加方式打开日志文件、pthread_create。
 * 成功返回 ERR_OK。
 */
int logger_start(Logger *logger, MessageQueue *queue, const char *log_path);

/*
 * 停止日志线程：关闭日志队列唤醒日志线程，pthread_join 回收线程并关闭文件。
 */
void logger_stop(Logger *logger);

/*
 * 直接向日志文件追加一条系统日志（带时间戳的 [系统] 行）。
 * 使用 O_APPEND 单次 write 写入，供主进程记录服务器启停、子进程异常退出与重启，
 * 以及子进程启动/退出等跨进程生命周期事件；必要时自动创建 logs 目录。
 * 成功返回 ERR_OK。
 */
int logger_append_system(const char *log_path, const char *fmt, ...);

#endif /* CHATROOM_LOGGER_H */
