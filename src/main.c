#include <stdio.h>
#include <stdlib.h>

#include "common.h"
#include "server_supervisor.h"

/*
 * 服务端进程入口。
 * 用法：./chat_server [port]
 * 仅负责解析命令行参数并交由主进程监督模块运行。
 */
int main(int argc, char *argv[])
{
    /* 使输出在重定向到文件时也按行刷新，便于观察父子进程日志 */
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

    return server_supervisor_run(port);
}
