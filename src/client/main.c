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
 * 客户端入口（Phase 3）。
 * 用法：./chat_client [ip] [port] [username]
 * 未提供 username 时会在连接后提示输入。
 * 输入 quit 或 EOF 主动断开连接。
 */

static void strip_newline(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) {
        s[--len] = '\0';
    }
}

int main(int argc, char *argv[])
{
    const char *server_ip = "127.0.0.1";
    uint16_t port = TCP_PORT;
    const char *username = NULL;
    char username_buf[MAX_USERNAME_LEN];

    if (argc > 4) {
        fprintf(stderr, "用法: %s [ip] [port] [username]\n", argv[0]);
        return EXIT_FAILURE;
    }
    if (argc >= 2) {
        server_ip = argv[1];
    }
    if (argc >= 3) {
        char *end = NULL;
        long value = strtol(argv[2], &end, 10);
        if (end == argv[2] || *end != '\0' || value < 1 || value > 65535) {
            fprintf(stderr, "无效端口: %s\n", argv[2]);
            return EXIT_FAILURE;
        }
        port = (uint16_t)value;
    }
    if (argc == 4) {
        username = argv[3];
        if (username[0] == '\0' || strlen(username) >= MAX_USERNAME_LEN) {
            fprintf(stderr, "用户名长度需为 1~%d 个字符\n", MAX_USERNAME_LEN - 1);
            return EXIT_FAILURE;
        }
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

    LineReader reader;
    proto_reader_init(&reader, fd);

    char reply[PROTO_MAX_LINE_LEN];
    char frame[PROTO_MAX_LINE_LEN];

    if (username == NULL) {
        printf("请输入用户名: ");
        fflush(stdout);
        if (fgets(username_buf, sizeof(username_buf), stdin) == NULL) {
            printf("\n未输入用户名，退出\n");
            close(fd);
            return EXIT_FAILURE;
        }
        if (strchr(username_buf, '\n') == NULL && !feof(stdin)) {
            int ch;
            while ((ch = getchar()) != '\n' && ch != EOF) {
            }
            fprintf(stderr, "用户名过长，最多 %d 个字符\n", MAX_USERNAME_LEN - 1);
            close(fd);
            return EXIT_FAILURE;
        }
        strip_newline(username_buf);
        if (username_buf[0] == '\0') {
            fprintf(stderr, "用户名不能为空\n");
            close(fd);
            return EXIT_FAILURE;
        }
        username = username_buf;
    }

    /* 先完成 TCP 登录，再进入消息循环 */
    snprintf(frame, sizeof(frame), "%s|%s", PROTO_CMD_LOGIN, username);
    int rc = proto_send_line(fd, frame);
    if (rc != ERR_OK) {
        fprintf(stderr, "发送登录请求失败 (%d)\n", rc);
        close(fd);
        return EXIT_FAILURE;
    }

    rc = proto_recv_line(&reader, reply, sizeof(reply));
    if (rc == 1 && strncmp(reply, PROTO_RESP_LOGIN_OK "|",
                           sizeof(PROTO_RESP_LOGIN_OK "|") - 1) == 0) {
        printf("登录成功，欢迎 %s\n", username);
    } else if (rc == 1 && strncmp(reply, PROTO_RESP_LOGIN_FAIL "|",
                                  sizeof(PROTO_RESP_LOGIN_FAIL "|") - 1) == 0) {
        const char *reason = reply + sizeof(PROTO_RESP_LOGIN_FAIL "|") - 1;
        printf("登录失败: %s\n", reason);
        close(fd);
        return EXIT_FAILURE;
    } else if (rc == 1 && strncmp(reply, PROTO_RESP_ERROR "|",
                                  sizeof(PROTO_RESP_ERROR "|") - 1) == 0) {
        const char *reason = reply + sizeof(PROTO_RESP_ERROR "|") - 1;
        printf("连接被拒绝: %s\n", reason);
        close(fd);
        return EXIT_FAILURE;
    } else if (rc == 0) {
        printf("服务器已关闭连接\n");
        close(fd);
        return EXIT_FAILURE;
    } else if (rc == ERR_INVALID_PROTO) {
        printf("服务器登录响应格式错误\n");
        close(fd);
        return EXIT_FAILURE;
    } else {
        printf("接收登录响应失败 (%d)\n", rc);
        close(fd);
        return EXIT_FAILURE;
    }

    printf("已连接服务器 %s:%u，输入消息回车发送，输入 quit 退出\n",
           server_ip, (unsigned int)port);

    char input[PROTO_MAX_LINE_LEN];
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
            rc = proto_send_line(fd, PROTO_CMD_QUIT);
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

        rc = proto_send_line(fd, input);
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
