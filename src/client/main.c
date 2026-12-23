#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common.h"
#include "protocol.h"
#include "udp_client.h"

/*
 * 客户端入口（Phase 7）。
 * 用法：./chat_client [ip] [port] [username]
 * 主线程负责键盘输入与发送，TCP 接收线程负责异步接收并显示服务器消息，
 * UDP 心跳线程负责每 5 秒发送 HEARTBEAT|<session_id>。
 * 输入 quit 或 EOF 主动断开连接。
 */

typedef struct {
    LineReader reader;
    volatile int connected;
} RecvContext;

static void strip_newline(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) {
        s[--len] = '\0';
    }
}

static void print_server_line(const char *line)
{
    if (strncmp(line, PROTO_RESP_MSG "|",
                sizeof(PROTO_RESP_MSG "|") - 1) == 0) {
        const char *rest = line + sizeof(PROTO_RESP_MSG "|") - 1;
        const char *sep = strchr(rest, PROTO_FIELD_SEP);
        if (sep != NULL) {
            printf("[群聊] %.*s: %s\n", (int)(sep - rest), rest, sep + 1);
        } else {
            printf("[群聊] %s\n", rest);
        }
    } else if (strncmp(line, PROTO_RESP_PRIVATE "|",
                       sizeof(PROTO_RESP_PRIVATE "|") - 1) == 0) {
        const char *rest = line + sizeof(PROTO_RESP_PRIVATE "|") - 1;
        const char *sep = strchr(rest, PROTO_FIELD_SEP);
        if (sep != NULL) {
            printf("[私聊] %.*s: %s\n", (int)(sep - rest), rest, sep + 1);
        } else {
            printf("[私聊] %s\n", rest);
        }
    } else if (strncmp(line, PROTO_RESP_NOTICE "|",
                       sizeof(PROTO_RESP_NOTICE "|") - 1) == 0) {
        printf("[通知] %s\n", line + sizeof(PROTO_RESP_NOTICE "|") - 1);
    } else if (strncmp(line, PROTO_RESP_USERLIST "|",
                       sizeof(PROTO_RESP_USERLIST "|") - 1) == 0) {
        printf("[在线用户] %s\n", line + sizeof(PROTO_RESP_USERLIST "|") - 1);
    } else if (strncmp(line, PROTO_RESP_ERROR "|",
                       sizeof(PROTO_RESP_ERROR "|") - 1) == 0) {
        printf("[错误] %s\n", line + sizeof(PROTO_RESP_ERROR "|") - 1);
    } else {
        printf("[服务器] %s\n", line);
    }
    fflush(stdout);
}

static void *recv_thread(void *arg)
{
    RecvContext *ctx = (RecvContext *)arg;
    char line[PROTO_MAX_LINE_LEN];

    for (;;) {
        int rc = proto_recv_line(&ctx->reader, line, sizeof(line));
        if (rc == 0) {
            printf("\n服务器已关闭连接\n");
            fflush(stdout);
            break;
        }
        if (rc == ERR_INVALID_PROTO) {
            printf("\n收到超长或格式错误的消息，已忽略\n");
            fflush(stdout);
            continue;
        }
        if (rc < 0) {
            printf("\n接收失败 (%d)，连接已断开\n", rc);
            fflush(stdout);
            break;
        }
        print_server_line(line);
    }

    ctx->connected = 0;
    return NULL;
}

static void free_line_from_stdin(void)
{
    int ch;
    while ((ch = getchar()) != '\n' && ch != EOF) {
    }
}

int main(int argc, char *argv[])
{
    setvbuf(stdout, NULL, _IOLBF, 0);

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

    RecvContext ctx;
    proto_reader_init(&ctx.reader, fd);
    ctx.connected = 1;

    char reply[PROTO_MAX_LINE_LEN];
    char frame[PROTO_MAX_LINE_LEN];
    char session_id[MAX_SESSION_ID_LEN];

    if (username == NULL) {
        printf("请输入用户名: ");
        fflush(stdout);
        if (fgets(username_buf, sizeof(username_buf), stdin) == NULL) {
            printf("\n未输入用户名，退出\n");
            close(fd);
            return EXIT_FAILURE;
        }
        if (strchr(username_buf, '\n') == NULL && !feof(stdin)) {
            free_line_from_stdin();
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

    /* 先完成 TCP 登录，再启动接收线程 */
    snprintf(frame, sizeof(frame), "%s|%s", PROTO_CMD_LOGIN, username);
    int rc = proto_send_line(fd, frame);
    if (rc != ERR_OK) {
        fprintf(stderr, "发送登录请求失败 (%d)\n", rc);
        close(fd);
        return EXIT_FAILURE;
    }

    rc = proto_recv_line(&ctx.reader, reply, sizeof(reply));
    if (rc == 1 && strncmp(reply, PROTO_RESP_LOGIN_OK "|",
                           sizeof(PROTO_RESP_LOGIN_OK "|") - 1) == 0) {
        /* 保存登录成功后服务器分配的 session_id，用于 UDP 心跳验证 */
        const char *sid = reply + sizeof(PROTO_RESP_LOGIN_OK "|") - 1;
        if (sid[0] == '\0' || strlen(sid) >= sizeof(session_id)) {
            printf("登录响应中的 session_id 无效\n");
            close(fd);
            return EXIT_FAILURE;
        }
        snprintf(session_id, sizeof(session_id), "%s", sid);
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

    printf("已连接服务器 %s:%u\n", server_ip, (unsigned int)port);

    /* 登录成功后启动 UDP 心跳线程（每 5 秒发送 HEARTBEAT|<session_id>） */
    UdpHeartbeat heartbeat;
    int heartbeat_started = 0;
    rc = udp_client_start(&heartbeat, server_ip, UDP_PORT, session_id);
    if (rc != ERR_OK) {
        fprintf(stderr, "UDP 心跳启动失败 (%d)\n", rc);
        close(fd);
        return EXIT_FAILURE;
    }
    heartbeat_started = 1;
    printf("UDP 心跳已启动（每 %d 秒发送一次）\n", HEARTBEAT_INTERVAL_SEC);

    printf("直接输入内容发送群聊；PRIVATE|用户名|内容 发送私聊；LIST 查看在线用户；quit 退出\n");
    fflush(stdout);

    pthread_t recv_tid;
    rc = pthread_create(&recv_tid, NULL, recv_thread, &ctx);
    if (rc != 0) {
        fprintf(stderr, "pthread_create 失败: %s\n", strerror(rc));
        if (heartbeat_started) {
            udp_client_stop(&heartbeat);
        }
        close(fd);
        return EXIT_FAILURE;
    }

    char input[PROTO_MAX_LINE_LEN];
    int sent_quit = 0;

    while (ctx.connected && fgets(input, sizeof(input), stdin) != NULL) {
        size_t len = strlen(input);
        if (len > 0 && input[len - 1] == '\n') {
            input[--len] = '\0';
        } else if (!feof(stdin)) {
            free_line_from_stdin();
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
            proto_send_line(fd, PROTO_CMD_QUIT);
            sent_quit = 1;
            break;
        }

        if (strcmp(input, "LIST") == 0 || strcmp(input, "list") == 0) {
            snprintf(frame, sizeof(frame), "%s", PROTO_CMD_LIST);
        } else if (strncmp(input, PROTO_CMD_MSG "|",
                           sizeof(PROTO_CMD_MSG "|") - 1) == 0 ||
                   strncmp(input, PROTO_CMD_PRIVATE "|",
                           sizeof(PROTO_CMD_PRIVATE "|") - 1) == 0) {
            snprintf(frame, sizeof(frame), "%s", input);
        } else {
            /* 普通文本自动作为群聊消息发送 */
            const size_t prefix_len = sizeof(PROTO_CMD_MSG "|") - 1;
            if (len + prefix_len > PROTO_MAX_LINE_LEN - 2) {
                printf("消息过长，单条消息最多 %d 字节，请重新输入\n",
                       PROTO_MAX_LINE_LEN - 2 - (int)prefix_len);
                continue;
            }
            memcpy(frame, PROTO_CMD_MSG "|", prefix_len);
            memcpy(frame + prefix_len, input, len + 1);
        }

        rc = proto_send_line(fd, frame);
        if (rc != ERR_OK) {
            printf("发送失败 (%d)，连接已断开\n", rc);
            shutdown(fd, SHUT_RDWR);
            ctx.connected = 0;
            break;
        }
    }

    if (!sent_quit && feof(stdin) && ctx.connected) {
        /* 输入结束（Ctrl+D）：主动发送 QUIT */
        proto_send_line(fd, PROTO_CMD_QUIT);
    }

    /* 设置退出标志，回收 UDP 心跳线程并关闭 UDP Socket */
    if (heartbeat_started) {
        udp_client_stop(&heartbeat);
    }

    pthread_join(recv_tid, NULL);
    close(fd);

    if (sent_quit || feof(stdin)) {
        printf("已断开连接\n");
    }
    return EXIT_SUCCESS;
}
