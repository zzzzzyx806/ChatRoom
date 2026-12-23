#include <stdio.h>

#include "common.h"

/*
 * 客户端入口占位（Phase 1）。
 * 后续阶段将在此实现主线程、TCP 接收线程与 UDP 心跳线程。
 */
int main(void)
{
    printf("ChatRoom client skeleton (Phase 1)\n");
    printf("Server TCP port: %d, UDP port: %d\n", TCP_PORT, UDP_PORT);
    return 0;
}
