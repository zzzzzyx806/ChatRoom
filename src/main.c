#include <stdio.h>
#include <stdlib.h>

#include "common.h"
#include "tcp_server.h"

/*
 * 服务端入口（Phase 3）。
 * 用法：./chat_server [port]
 * 后续阶段将在此实现主进程 fork/监控与 chat_core 工作子进程逻辑。
 */
int main(int argc, char *argv[])
{
    /* 使输出在重定向到文件时也按行刷新，便于观察运行日志 */
    setvbuf(stdout, NULL, _IOLBF, 0);

    uint16_t port = TCP_PORT;

    if (argc > 2) {
        fprintf(stderr, "用法: %s [port]\n", argv[0]);
        return EXIT_FAILURE;
    }
    if (argc == 2) {
        char *end = NULL;
        long value = strtol(argv[1], &end, 10);
        if (end == argv[1] || *end != '\0' || value < 1 || value > 65535) {
            fprintf(stderr, "无效端口: %s\n", argv[1]);
            return EXIT_FAILURE;
        }
        port = (uint16_t)value;
    }

    int rc = tcp_server_run(port);
    if (rc != ERR_OK) {
        fprintf(stderr, "TCP 服务器异常退出: %d\n", rc);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
