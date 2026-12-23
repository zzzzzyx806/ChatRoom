#include "logger.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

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
    case CHAT_MSG_LOGOUT_ABNORMAL:
        fprintf(file, "[%s] [异常掉线] 用户 %s 异常掉线\n",
                timebuf, msg->sender);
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

int logger_append_system(const char *log_path, const char *fmt, ...)
{
    if (log_path == NULL || fmt == NULL) {
        return ERR_INVALID_ARG;
    }

    if (mkdir("logs", 0755) < 0 && errno != EEXIST) {
        return ERR_IO;
    }

    char detail[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(detail, sizeof(detail), fmt, ap);
    va_end(ap);

    char timebuf[32];
    format_time(time(NULL), timebuf, sizeof(timebuf));

    char line[768];
    int len = snprintf(line, sizeof(line), "[%s] [系统] %s\n",
                       timebuf, detail);
    if (len <= 0 || (size_t)len >= sizeof(line)) {
        len = (int)sizeof(line) - 1;
    }

    int fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) {
        return ERR_IO;
    }

    /* O_APPEND + 单次 write，尽量保证父子进程追加的整行日志不交错 */
    ssize_t written = write(fd, line, (size_t)len);
    close(fd);
    if (written != (ssize_t)len) {
        return ERR_IO;
    }
    return ERR_OK;
}
