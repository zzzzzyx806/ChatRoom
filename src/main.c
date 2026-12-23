#include <stdio.h>

#include "common.h"

/*
 * 服务端入口占位（Phase 1）。
 * 后续阶段将在此实现主进程 fork/监控与 chat_core 工作子进程逻辑。
 */
int main(void)
{
    printf("ChatRoom server skeleton (Phase 1)\n");
    printf("TCP port: %d, UDP port: %d, max clients: %d\n",
           TCP_PORT, UDP_PORT, MAX_CLIENTS);
    return 0;
}
