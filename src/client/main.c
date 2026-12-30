#include <errno.h>
#include <pthread.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "client_command_runner.h"
#include "client_connection_state.h"
#include "client_transport.h"
#include "common.h"
#include "tcp_receiver.h"
#include "terminal_output.h"
#include "udp_heartbeat.h"

/*
 * 客户端入口。
 * 用法：./chat_client [ip] [port] [username]
 *
 * 线程模型：
 *   - 主线程：读取键盘输入，交由命令执行模块解析并发送
 *   - TCP 接收线程：异步接收服务器消息，通过终端输出模块互斥输出
 *   - UDP 心跳线程：每 5 秒发送 HEARTBEAT|<session_id>
 */

static void free_line_from_stdin(void)
{
    int ch;
    while ((ch = getchar()) != '\n' && ch != EOF) {
    }
}

static void strip_newline(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) {
        s[--len] = '\0';
    }
}

int main(int argc, char *argv[])
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    terminal_output_init();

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

    ClientTransport transport;
    int rc = client_transport_open(&transport, server_ip, port);
    if (rc != ERR_OK) {
        return EXIT_FAILURE;
    }

    if (username == NULL) {
        printf("请输入用户名: ");
        fflush(stdout);
        if (fgets(username_buf, sizeof(username_buf), stdin) == NULL) {
            printf("\n未输入用户名，退出\n");
            client_transport_close(&transport);
            return EXIT_FAILURE;
        }
        if (strchr(username_buf, '\n') == NULL && !feof(stdin)) {
            free_line_from_stdin();
            fprintf(stderr, "用户名过长，最多 %d 个字符\n", MAX_USERNAME_LEN - 1);
            client_transport_close(&transport);
            return EXIT_FAILURE;
        }
        strip_newline(username_buf);
        if (username_buf[0] == '\0') {
            fprintf(stderr, "用户名不能为空\n");
            client_transport_close(&transport);
            return EXIT_FAILURE;
        }
        username = username_buf;
    }

    /* 先完成 TCP 登录，再启动接收线程与 UDP 心跳线程 */
    char session_id[MAX_SESSION_ID_LEN];
    rc = client_transport_login(&transport, username,
                                session_id, sizeof(session_id));
    if (rc != ERR_OK) {
        client_transport_close(&transport);
        return EXIT_FAILURE;
    }

    ClientConnectionState state;
    rc = client_connection_state_init(&state);
    if (rc != ERR_OK) {
        terminal_output_print("初始化连接状态失败 (%d)", rc);
        client_transport_close(&transport);
        return EXIT_FAILURE;
    }

    terminal_output_print("登录成功，欢迎 %s", username);
    terminal_output_print("已连接服务器 %s:%u", server_ip, (unsigned int)port);

    /* 登录成功后启动 UDP 心跳线程（每 5 秒发送 HEARTBEAT|<session_id>） */
    UdpHeartbeat heartbeat;
    int heartbeat_started = 0;
    rc = udp_heartbeat_start(&heartbeat, server_ip, UDP_PORT, session_id);
    if (rc != ERR_OK) {
        terminal_output_print("UDP 心跳启动失败 (%d)", rc);
        client_connection_state_destroy(&state);
        client_transport_close(&transport);
        return EXIT_FAILURE;
    }
    heartbeat_started = 1;
    terminal_output_print("UDP 心跳已启动（每 %d 秒发送一次）",
                          HEARTBEAT_INTERVAL_SEC);
    terminal_output_print("输入 /help 查看命令帮助");

    TcpReceiverContext recv_ctx;
    recv_ctx.transport = &transport;
    recv_ctx.state = &state;
    pthread_t recv_tid;
    rc = pthread_create(&recv_tid, NULL, tcp_receiver_thread, &recv_ctx);
    if (rc != 0) {
        terminal_output_print("创建 TCP 接收线程失败: %s", strerror(rc));
        if (heartbeat_started) {
            udp_heartbeat_stop(&heartbeat);
        }
        client_connection_state_destroy(&state);
        client_transport_close(&transport);
        return EXIT_FAILURE;
    }

    char input[PROTO_MAX_LINE_LEN];
    int exit_is_abnormal = 0;

    for (;;) {
        if (!client_connection_state_is_connected(&state)) {
            if (!client_connection_state_is_local_quit(&state)) {
                exit_is_abnormal = 1;
            }
            break;
        }

        terminal_output_prompt();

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
            terminal_output_print("[客户端] 等待输入失败: %s", strerror(errno));
            exit_is_abnormal = 1;
            break;
        }
        if (pr == 0) {
            continue;
        }

        if (fgets(input, sizeof(input), stdin) == NULL) {
            /* 标准输入结束（Ctrl+D 或管道关闭）：主动发送 QUIT */
            terminal_output_input_started();
            if (!client_connection_state_is_connected(&state)) {
                if (!client_connection_state_is_local_quit(&state)) {
                    exit_is_abnormal = 1;
                }
                break;
            }
            ClientRunResult quit_result =
                client_command_request_quit(&transport, &state);
            if (quit_result == CLIENT_RUN_EXIT_ABNORMAL) {
                exit_is_abnormal = 1;
            }
            break;
        }
        terminal_output_input_started();

        size_t len = strlen(input);
        if (len > 0 && input[len - 1] == '\n') {
            input[--len] = '\0';
        } else if (!feof(stdin)) {
            free_line_from_stdin();
            terminal_output_print("输入过长，单条消息最多 %d 字节，请重新输入",
                                  PROTO_MAX_LINE_LEN - 2);
            continue;
        }
        if (len > 0 && input[len - 1] == '\r') {
            input[--len] = '\0';
        }
        if (len == 0) {
            continue;
        }

        ClientRunResult run_result =
            client_command_run(&transport, &state, input);
        if (run_result == CLIENT_RUN_EXIT_ABNORMAL) {
            exit_is_abnormal = 1;
            break;
        }
        if (run_result == CLIENT_RUN_EXIT_NORMAL) {
            break;
        }
    }

    /* 线程退出同步：先停止 UDP 心跳线程，再等待 TCP 接收线程结束 */
    if (heartbeat_started) {
        udp_heartbeat_stop(&heartbeat);
    }
    pthread_join(recv_tid, NULL);
    client_transport_close(&transport);
    client_connection_state_destroy(&state);

    if (exit_is_abnormal) {
        terminal_output_print("[客户端] 连接异常，客户端退出");
        return EXIT_FAILURE;
    }
    terminal_output_print("已断开连接");
    return EXIT_SUCCESS;
}
