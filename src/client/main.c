#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common.h"
#include "protocol.h"

/*
 * 客户端入口（Phase 2）。
 * 用法：./chat_client [ip] [port]
 * 输入 quit 或 EOF 主动断开连接。
 */
int main(int argc, char *argv[])
{
    const char *server_ip = "127.0.0.1";
    uint16_t port = TCP_PORT;

    if (argc > 3) {
        fprintf(stderr, "用法: %s [ip] [port]\n", argv[0]);
        return EXIT_FAILURE;
    }
    if (argc >= 2) {
        server_ip = argv[1];
    }
    if (argc == 3) {
        char *end = NULL;
        long value = strtol(argv[2], &end, 10);
        if (end == argv[2] || *end != '\0' || value < 1 || value > 65535) {
            fprintf(stderr, "无效端口: %s\n", argv[2]);
            return EXIT_FAILURE;
        }
        port = (uint16_t)value;
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(port);
    if (inet_pton(AF_INET, server_ip, &server_addr.sin_addr) != 1) {
        fprintf(stderr, "无效服务器地址: %s\n", server_ip);
        close(fd);
        return EXIT_FAILURE;
    }

    if (connect(fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("connect");
        close(fd);
        return EXIT_FAILURE;
    }

    printf("已连接服务器 %s:%u，输入消息回车发送，输入 quit 退出\n",
           server_ip, (unsigned int)port);

    LineReader reader;
    proto_reader_init(&reader, fd);

    char input[PROTO_MAX_LINE_LEN];
    char reply[PROTO_MAX_LINE_LEN];
    int running = 1;

    while (running && fgets(input, sizeof(input), stdin) != NULL) {
        size_t len = strlen(input);

        if (len > 0 && input[len - 1] == '\n') {
            input[--len] = '\0';
        } else if (!feof(stdin)) {
            /* 输入超过缓冲区长度：丢弃本行剩余字符 */
            int ch;
            while ((ch = getchar()) != '\n' && ch != EOF) {
            }
            printf("输入过长，单条消息最多 %d 字节，请重新输入\n",
                   PROTO_MAX_LINE_LEN - 2);
            continue;
        }
        if (len > 0 && input[len - 1] == '\r') {
            input[--len] = '\0';
        }
        if (len == 0) {
            continue;
        }

        if (strcmp(input, "quit") == 0 || strcmp(input, PROTO_CMD_QUIT) == 0) {
            int rc = proto_send_line(fd, PROTO_CMD_QUIT);
            if (rc == ERR_OK) {
                rc = proto_recv_line(&reader, reply, sizeof(reply));
                if (rc == 1) {
                    printf("服务器回复: %s\n", reply);
                }
            }
            printf("已断开连接\n");
            running = 0;
            break;
        }

        int rc = proto_send_line(fd, input);
        if (rc != ERR_OK) {
            printf("发送失败 (%d)，连接已断开\n", rc);
            break;
        }

        rc = proto_recv_line(&reader, reply, sizeof(reply));
        if (rc == 1) {
            printf("服务器回复: %s\n", reply);
        } else if (rc == 0) {
            printf("服务器已关闭连接\n");
            break;
        } else if (rc == ERR_INVALID_PROTO) {
            printf("服务器回复格式错误或超长，已忽略\n");
        } else {
            printf("接收失败 (%d)，连接已断开\n", rc);
            break;
        }
    }

    if (running && feof(stdin)) {
        /* 输入结束（Ctrl+D）：主动发送 QUIT 后断开 */
        proto_send_line(fd, PROTO_CMD_QUIT);
        printf("输入结束，已断开连接\n");
    }

    close(fd);
    return EXIT_SUCCESS;
}
