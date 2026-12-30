#include "tcp_receiver.h"

#include <string.h>

#include "common.h"
#include "protocol.h"
#include "server_message_printer.h"
#include "terminal_output.h"

/* TCP 接收线程：异步接收并显示服务器消息 */
void *tcp_receiver_thread(void *arg)
{
    TcpReceiverContext *ctx = (TcpReceiverContext *)arg;
    char line[PROTO_MAX_LINE_LEN];

    for (;;) {
        int rc = proto_recv_line(&ctx->transport->reader, line, sizeof(line));
        if (rc == 0) {
            int was_local_quit = 0;
            client_connection_state_mark_disconnected(ctx->state,
                                                      &was_local_quit);
            if (was_local_quit) {
                terminal_output_print("[连接] 服务器已关闭连接");
            } else {
                terminal_output_print("[连接] 服务器异常断开，连接已关闭");
            }
            break;
        }
        if (rc == ERR_INVALID_PROTO) {
            terminal_output_print("[客户端] 收到超长或格式错误的消息，已忽略");
            continue;
        }
        if (rc < 0) {
            int was_local_quit = 0;
            client_connection_state_mark_disconnected(ctx->state,
                                                      &was_local_quit);
            if (was_local_quit) {
                terminal_output_print("[连接] 与服务器连接已断开 (%d)", rc);
            } else {
                terminal_output_print("[连接] 与服务器通信失败 (%d)，连接异常断开",
                                      rc);
            }
            break;
        }

        server_message_print(line);

        /* BYE 表示服务器已确认退出，接收线程可以直接结束等待 */
        if (strcmp(line, PROTO_RESP_BYE) == 0) {
            client_connection_state_mark_disconnected(ctx->state, NULL);
            break;
        }
    }
    return NULL;
}
