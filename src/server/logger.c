#include "logger.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "common.h"

static void format_time(time_t timestamp, char *buf, size_t buf_size)
{
    if (timestamp == 0) {
        timestamp = time(NULL);
    }
    struct tm tm_info;
    localtime_r(&timestamp, &tm_info);
    strftime(buf, buf_size, "%Y-%m-%d %H:%M:%S", &tm_info);
}

static void write_log_message(FILE *file, const ChatMessage *msg)
{
    char timebuf[32];
    format_time(msg->timestamp, timebuf, sizeof(timebuf));

    switch (msg->type) {
    case CHAT_MSG_GROUP:
        fprintf(file, "[%s] [群聊] %s: %s\n",
                timebuf, msg->sender, msg->content);
        break;
    case CHAT_MSG_PRIVATE:
        fprintf(file, "[%s] [私聊] %s -> %s: %s\n",
                timebuf, msg->sender, msg->receiver, msg->content);
        break;
    case CHAT_MSG_LOGIN:
        fprintf(file, "[%s] [上线] 用户 %s 上线\n", timebuf, msg->sender);
        break;
    case CHAT_MSG_LOGOUT:
        fprintf(file, "[%s] [下线] 用户 %s 下线\n", timebuf, msg->sender);
        break;
    case CHAT_MSG_SYSTEM:
        fprintf(file, "[%s] [系统] %s\n", timebuf, msg->content);
        break;
    default:
        break;
    }
    fflush(file);
}

static void *logger_thread(void *arg)
{
    Logger *logger = (Logger *)arg;
    ChatMessage msg;

    while (message_queue_pop(logger->queue, &msg) == ERR_OK) {
        write_log_message(logger->file, &msg);
    }
    return NULL;
}

int logger_start(Logger *logger, MessageQueue *queue, const char *log_path)
{
    if (logger == NULL || queue == NULL || log_path == NULL) {
        return ERR_INVALID_ARG;
    }

    memset(logger, 0, sizeof(*logger));
    logger->queue = queue;
    snprintf(logger->path, sizeof(logger->path), "%s", log_path);

    /* 确保日志目录存在（默认 logs/chatroom.log） */
    if (mkdir("logs", 0755) < 0 && errno != EEXIST) {
        perror("mkdir logs");
        return ERR_IO;
    }

    logger->file = fopen(log_path, "a");
    if (logger->file == NULL) {
        perror("fopen log file");
        return ERR_IO;
    }

    int rc = pthread_create(&logger->thread, NULL, logger_thread, logger);
    if (rc != 0) {
        fprintf(stderr, "pthread_create(logger) 失败: %s\n", strerror(rc));
        fclose(logger->file);
        logger->file = NULL;
        return ERR_THREAD;
    }
    logger->started = 1;
    return ERR_OK;
}

void logger_stop(Logger *logger)
{
    if (logger == NULL || !logger->started) {
        return;
    }

    /* 唤醒并等待日志线程退出 */
    message_queue_shutdown(logger->queue);
    pthread_join(logger->thread, NULL);
    if (logger->file != NULL) {
        fflush(logger->file);
        fclose(logger->file);
        logger->file = NULL;
    }
    logger->started = 0;
}
