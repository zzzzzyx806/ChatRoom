#include "chat_core.h"

#include <stdio.h>
#include <unistd.h>

#include "common.h"
#include "logger.h"
#include "tcp_server.h"

/*
 * 工作子进程入口。
 * 注意：所有服务线程都在 chat_core() -> tcp_server_run() 内创建，
 * 主进程在 fork 之前不会创建任何线程。
 */
int chat_core(uint16_t port)
{
    printf("[chat_core] 工作子进程启动 pid=%ld 端口=%u\n",
           (long)getpid(), (unsigned int)port);
    logger_append_system(LOG_FILE_PATH,
                         "工作子进程启动: pid=%ld, 端口=%u",
                         (long)getpid(), (unsigned int)port);

    int rc = tcp_server_run(port);
    if (rc != ERR_OK) {
        fprintf(stderr, "[chat_core] 服务异常退出: %d\n", rc);
        logger_append_system(LOG_FILE_PATH,
                             "工作子进程服务异常退出: pid=%ld, 错误码=%d",
                             (long)getpid(), rc);
    } else {
        printf("[chat_core] 服务正常退出\n");
        logger_append_system(LOG_FILE_PATH,
                             "工作子进程正常退出: pid=%ld", (long)getpid());
    }
    return rc;
}
