#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "client_ui.h"
#include "common.h"
#include "protocol.h"
#include "udp_client.h"

/*
 * 客户端入口（Phase 8）。
 * 用法：./chat_client [ip] [port] [username]
 *
 * 线程模型：
 *   - 主线程：读取键盘输入、解析客户端命令（/list /all /to /quit /help）并发送
 *   - TCP 接收线程：异步接收服务器消息，统一通过 client_ui 互斥输出到终端
 *   - UDP 心跳线程：每 5 秒发送 HEARTBEAT|<session_id>
 *
 * 同步与退出：
 *   - 使用互斥锁 + 条件变量保护连接状态，主线程通过 poll 定期检查连接状态，
 *     可在服务器异常断开时及时退出，而不是阻塞在 fgets 上
 *   - 退出时设置 UDP 退出标志、pthread_join 回收 UDP 心跳线程与 TCP 接收线程
 */

typedef struct {
    LineReader reader;
    pthread_mutex_t mutex;      /* 保护 connected / local_quit 状态 */
    pthread_cond_t cond;        /* 连接状态变化时唤醒等待线程 */
    int connected;              /* 与服务器的连接是否仍然有效 */
    int local_quit;             /* 主线程是否已主动请求退出 */
} RecvContext;

static int context_is_connected(RecvContext *ctx)
{
    pthread_mutex_lock(&ctx->mutex);
    int connected = ctx->connected;
    pthread_mutex_unlock(&ctx->mutex);
    return connected;
}

static void context_mark_quit(RecvContext *ctx)
{
    pthread_mutex_lock(&ctx->mutex);
    ctx->local_quit = 1;
    pthread_mutex_unlock(&ctx->mutex);
}

static void context_mark_disconnected(RecvContext *ctx, int *was_local_quit)
{
    pthread_mutex_lock(&ctx->mutex);
    if (was_local_quit != NULL) {
        *was_local_quit = ctx->local_quit;
    }
    ctx->connected = 0;
    pthread_cond_broadcast(&ctx->cond);
    pthread_mutex_unlock(&ctx->mutex);
}

static void strip_newline(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) {
        s[--len] = '\0';
    }
}

/* 格式化并输出服务器推送的一行消息（由 TCP 接收线程调用） */
static void print_server_line(const char *line)
{
    if (strncmp(line, PROTO_RESP_MSG "|",
                sizeof(PROTO_RESP_MSG "|") - 1) == 0) {
        const char *rest = line + sizeof(PROTO_RESP_MSG "|") - 1;
        const char *sep = strchr(rest, PROTO_FIELD_SEP);
        if (sep != NULL) {
            client_ui_print("[群聊] %.*s: %s",
                            (int)(sep - rest), rest, sep + 1);
        } else {
            client_ui_print("[群聊] %s", rest);
        }
    } else if (strncmp(line, PROTO_RESP_PRIVATE "|",
                       sizeof(PROTO_RESP_PRIVATE "|") - 1) == 0) {
        const char *rest = line + sizeof(PROTO_RESP_PRIVATE "|") - 1;
        const char *sep = strchr(rest, PROTO_FIELD_SEP);
        if (sep != NULL) {
            client_ui_print("[私聊] %.*s: %s",
                            (int)(sep - rest), rest, sep + 1);
        } else {
            client_ui_print("[私聊] %s", rest);
        }
    } else if (strncmp(line, PROTO_RESP_NOTICE "|",
                       sizeof(PROTO_RESP_NOTICE "|") - 1) == 0) {
        client_ui_print("[通知] %s", line + sizeof(PROTO_RESP_NOTICE "|") - 1);
    } else if (strncmp(line, PROTO_RESP_USERLIST "|",
                       sizeof(PROTO_RESP_USERLIST "|") - 1) == 0) {
        client_ui_print("[在线用户] %s",
                        line + sizeof(PROTO_RESP_USERLIST "|") - 1);
    } else if (strncmp(line, PROTO_RESP_ERROR "|",
                       sizeof(PROTO_RESP_ERROR "|") - 1) == 0) {
        client_ui_print("[错误] %s", line + sizeof(PROTO_RESP_ERROR "|") - 1);
    } else {
        client_ui_print("[服务器] %s", line);
    }
}

/* TCP 接收线程：异步接收并显示服务器消息 */
static void *recv_thread(void *arg)
{
    RecvContext *ctx = (RecvContext *)arg;
    char line[PROTO_MAX_LINE_LEN];

    for (;;) {
        int rc = proto_recv_line(&ctx->reader, line, sizeof(line));
        if (rc == 0) {
            int was_local_quit = 0;
            context_mark_disconnected(ctx, &was_local_quit);
            if (was_local_quit) {
                client_ui_print("[连接] 服务器已关闭连接");
            } else {
                client_ui_print("[连接] 服务器异常断开，连接已关闭");
            }
            break;
        }
        if (rc == ERR_INVALID_PROTO) {
            client_ui_print("[客户端] 收到超长或格式错误的消息，已忽略");
            continue;
        }
        if (rc < 0) {
            int was_local_quit = 0;
            context_mark_disconnected(ctx, &was_local_quit);
            if (was_local_quit) {
                client_ui_print("[连接] 与服务器连接已断开 (%d)", rc);
            } else {
                client_ui_print("[连接] 与服务器通信失败 (%d)，连接异常断开",
                                rc);
            }
            break;
        }

        print_server_line(line);

        /* BYE 表示服务器已确认退出，接收线程可以直接结束等待 */
        if (strcmp(line, PROTO_RESP_BYE) == 0) {
            context_mark_disconnected(ctx, NULL);
            break;
        }
    }
    return NULL;
}

static void free_line_from_stdin(void)
{
    int ch;
    while ((ch = getchar()) != '\n' && ch != EOF) {
    }
}

static void print_help(void)
{
    client_ui_print("可用命令:");
    client_ui_print("  /list                 查看在线用户");
    client_ui_print("  /all <内容>           发送群聊消息");
    client_ui_print("  /to <用户名> <内容>   发送私聊消息");
    client_ui_print("  /quit                 退出聊天室");
    client_ui_print("  /help                 显示帮助");
    client_ui_print("兼容旧命令: 普通文本=群聊，MSG|<内容>，PRIVATE|<用户名>|<内容>，LIST，quit");
}

/* 构造并发送群聊消息；本地参数错误返回 ERR_INVALID_ARG 且不发送 */
static int send_group_message(int fd, const char *content)
{
    size_t content_len = strlen(content);
    if (content_len == 0) {
        client_ui_print("[客户端] 用法: /all <内容>");
        return ERR_INVALID_ARG;
    }
    if (content_len >= MAX_MSG_CONTENT_LEN) {
        client_ui_print("[客户端] 消息过长，群聊内容最多 %d 字节",
                        MAX_MSG_CONTENT_LEN - 1);
        return ERR_INVALID_ARG;
    }

    char frame[PROTO_MAX_LINE_LEN];
    int n = snprintf(frame, sizeof(frame), "%s|%s",
                     PROTO_CMD_MSG, content);
    if (n < 0 || (size_t)n >= sizeof(frame)) {
        client_ui_print("[客户端] 消息过长，请缩短后重试");
        return ERR_INVALID_ARG;
    }
    return proto_send_line(fd, frame);
}

/* 构造并发送私聊消息；本地参数错误返回 ERR_INVALID_ARG 且不发送 */
static int send_private_message(int fd, const char *target, const char *content)
{
    size_t target_len = strlen(target);
    if (target_len == 0) {
        client_ui_print("[客户端] 用法: /to <用户名> <内容>");
        return ERR_INVALID_ARG;
    }
    if (target_len >= MAX_USERNAME_LEN) {
        client_ui_print("[客户端] 目标用户名过长，最多 %d 个字符",
                        MAX_USERNAME_LEN - 1);
        return ERR_INVALID_ARG;
    }
    if (strchr(target, PROTO_FIELD_SEP) != NULL) {
        client_ui_print("[客户端] 目标用户名不能包含 '|'");
        return ERR_INVALID_ARG;
    }
    size_t content_len = strlen(content);
    if (content_len == 0) {
        client_ui_print("[客户端] 用法: /to <用户名> <内容>");
        return ERR_INVALID_ARG;
    }
    if (content_len >= MAX_MSG_CONTENT_LEN) {
        client_ui_print("[客户端] 消息过长，私聊内容最多 %d 字节",
                        MAX_MSG_CONTENT_LEN - 1);
        return ERR_INVALID_ARG;
    }

    char frame[PROTO_MAX_LINE_LEN];
    int n = snprintf(frame, sizeof(frame), "%s|%s|%s",
                     PROTO_CMD_PRIVATE, target, content);
    if (n < 0 || (size_t)n >= sizeof(frame)) {
        client_ui_print("[客户端] 消息过长，请缩短后重试");
        return ERR_INVALID_ARG;
    }

    int rc = proto_send_line(fd, frame);
    if (rc == ERR_OK) {
        /* 私聊成功时服务器不回包，本地显示发送回显 */
        client_ui_print("[私聊 -> %s] %s", target, content);
    }
    return rc;
}

int main(int argc, char *argv[])
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    client_ui_init();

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

    /* 先完成 TCP 登录，再启动接收线程与 UDP 心跳线程 */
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

    /* 初始化线程共享的连接状态（互斥锁 + 条件变量） */
    pthread_mutex_init(&ctx.mutex, NULL);
    pthread_cond_init(&ctx.cond, NULL);
    ctx.connected = 1;
    ctx.local_quit = 0;

    client_ui_print("登录成功，欢迎 %s", username);
    client_ui_print("已连接服务器 %s:%u", server_ip, (unsigned int)port);

    /* 登录成功后启动 UDP 心跳线程（每 5 秒发送 HEARTBEAT|<session_id>） */
    UdpHeartbeat heartbeat;
    int heartbeat_started = 0;
    rc = udp_client_start(&heartbeat, server_ip, UDP_PORT, session_id);
    if (rc != ERR_OK) {
        client_ui_print("UDP 心跳启动失败 (%d)", rc);
        pthread_cond_destroy(&ctx.cond);
        pthread_mutex_destroy(&ctx.mutex);
        close(fd);
        return EXIT_FAILURE;
    }
    heartbeat_started = 1;
    client_ui_print("UDP 心跳已启动（每 %d 秒发送一次）",
                    HEARTBEAT_INTERVAL_SEC);
    client_ui_print("输入 /help 查看命令帮助");

    pthread_t recv_tid;
    rc = pthread_create(&recv_tid, NULL, recv_thread, &ctx);
    if (rc != 0) {
        client_ui_print("创建 TCP 接收线程失败: %s", strerror(rc));
        if (heartbeat_started) {
            udp_client_stop(&heartbeat);
        }
        pthread_cond_destroy(&ctx.cond);
        pthread_mutex_destroy(&ctx.mutex);
        close(fd);
        return EXIT_FAILURE;
    }

    char input[PROTO_MAX_LINE_LEN];
    int local_quit_sent = 0;
    int exit_is_abnormal = 0;

    for (;;) {
        if (!context_is_connected(&ctx)) {
            if (!local_quit_sent) {
                exit_is_abnormal = 1;
            }
            break;
        }

        client_ui_prompt();

        /* 使用带超时的 poll 等待输入，周期性检查服务器连接是否已断开 */
        struct pollfd pfd;
        pfd.fd = STDIN_FILENO;
        pfd.events = POLLIN;
        pfd.revents = 0;
        int pr = poll(&pfd, 1, 200);
        if (pr < 0) {
            if (errno == EINTR) {
                continue;
            }
            client_ui_print("[客户端] 等待输入失败: %s", strerror(errno));
            exit_is_abnormal = 1;
            break;
        }
        if (pr == 0) {
            continue;
        }

        if (fgets(input, sizeof(input), stdin) == NULL) {
            /* 标准输入结束（Ctrl+D 或管道关闭）：主动发送 QUIT */
            client_ui_input_started();
            if (!context_is_connected(&ctx)) {
                if (!local_quit_sent) {
                    exit_is_abnormal = 1;
                }
                break;
            }
            if (proto_send_line(fd, PROTO_CMD_QUIT) == ERR_OK) {
                local_quit_sent = 1;
                context_mark_quit(&ctx);
            } else {
                exit_is_abnormal = 1;
            }
            break;
        }
        client_ui_input_started();

        size_t len = strlen(input);
        if (len > 0 && input[len - 1] == '\n') {
            input[--len] = '\0';
        } else if (!feof(stdin)) {
            free_line_from_stdin();
            client_ui_print("输入过长，单条消息最多 %d 字节，请重新输入",
                            PROTO_MAX_LINE_LEN - 2);
            continue;
        }
        if (len > 0 && input[len - 1] == '\r') {
            input[--len] = '\0';
        }
        if (len == 0) {
            continue;
        }

        if (strcmp(input, "/help") == 0) {
            print_help();
            continue;
        }

        if (strcmp(input, "/quit") == 0 || strcmp(input, "quit") == 0 ||
            strcmp(input, "QUIT") == 0) {
            rc = proto_send_line(fd, PROTO_CMD_QUIT);
            if (rc == ERR_OK) {
                local_quit_sent = 1;
                context_mark_quit(&ctx);
            } else {
                client_ui_print("[客户端] 发送退出命令失败 (%d)，连接已断开",
                                rc);
                shutdown(fd, SHUT_RDWR);
                exit_is_abnormal = 1;
            }
            break;
        }

        if (strcmp(input, "/list") == 0 || strcmp(input, "LIST") == 0 ||
            strcmp(input, "list") == 0) {
            rc = proto_send_line(fd, PROTO_CMD_LIST);
        } else if (strncmp(input, "/all", 4) == 0 &&
                   (input[4] == '\0' || input[4] == ' ' || input[4] == '\t')) {
            const char *content = input + 4;
            while (*content == ' ' || *content == '\t') {
                content++;
            }
            rc = send_group_message(fd, content);
            if (rc == ERR_INVALID_ARG) {
                continue;
            }
        } else if (strncmp(input, "/to", 3) == 0 &&
                   (input[3] == '\0' || input[3] == ' ' || input[3] == '\t')) {
            const char *p = input + 3;
            while (*p == ' ' || *p == '\t') {
                p++;
            }
            const char *target = p;
            while (*p != '\0' && *p != ' ' && *p != '\t') {
                p++;
            }
            size_t target_len = (size_t)(p - target);
            while (*p == ' ' || *p == '\t') {
                p++;
            }
            const char *content = p;
            if (target_len == 0 || *content == '\0') {
                client_ui_print("[客户端] 用法: /to <用户名> <内容>");
                continue;
            }
            if (target_len >= MAX_USERNAME_LEN) {
                client_ui_print("[客户端] 目标用户名过长，最多 %d 个字符",
                                MAX_USERNAME_LEN - 1);
                continue;
            }
            char target_buf[MAX_USERNAME_LEN];
            memcpy(target_buf, target, target_len);
            target_buf[target_len] = '\0';
            rc = send_private_message(fd, target_buf, content);
            if (rc == ERR_INVALID_ARG) {
                continue;
            }
        } else if (input[0] == '/') {
            client_ui_print("[客户端] 未知命令: %s，输入 /help 查看帮助",
                            input);
            continue;
        } else if (strncmp(input, PROTO_CMD_MSG "|",
                           sizeof(PROTO_CMD_MSG "|") - 1) == 0 ||
                   strncmp(input, PROTO_CMD_PRIVATE "|",
                           sizeof(PROTO_CMD_PRIVATE "|") - 1) == 0) {
            /* 兼容旧协议命令，原样发送 */
            rc = proto_send_line(fd, input);
        } else {
            /* 普通文本默认作为群聊消息发送 */
            rc = send_group_message(fd, input);
            if (rc == ERR_INVALID_ARG) {
                continue;
            }
        }

        if (rc != ERR_OK) {
            client_ui_print("[客户端] 发送失败 (%d)，连接已断开", rc);
            shutdown(fd, SHUT_RDWR);
            exit_is_abnormal = 1;
            break;
        }
    }

    /* 线程退出同步：先停止 UDP 心跳线程，再等待 TCP 接收线程结束 */
    if (heartbeat_started) {
        udp_client_stop(&heartbeat);
    }
    pthread_join(recv_tid, NULL);
    close(fd);
    pthread_cond_destroy(&ctx.cond);
    pthread_mutex_destroy(&ctx.mutex);

    if (exit_is_abnormal) {
        client_ui_print("[客户端] 连接异常，客户端退出");
        return EXIT_FAILURE;
    }
    client_ui_print("已断开连接");
    return EXIT_SUCCESS;
}
