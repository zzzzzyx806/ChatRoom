#ifndef CHATROOM_CLIENT_TRANSPORT_H
#define CHATROOM_CLIENT_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

/*
 * 客户端 TCP 传输模块。
 * 负责建立 TCP 连接、完成 LOGIN 登录握手与 session_id 提取，
 * 并保存登录阶段使用的 LineReader，供后续 TCP 接收线程继续读取（避免丢失缓冲数据）。
 */

typedef struct {
    int fd;                 /* TCP Socket */
    LineReader reader;      /* 连接行读取器（登录握手与接收线程共用） */
} ClientTransport;

/*
 * 建立到服务器的 TCP 连接并初始化行读取器。
 * 成功返回 ERR_OK，失败返回负错误码。
 */
int client_transport_open(ClientTransport *transport, const char *server_ip,
                          uint16_t port);

/*
 * 发送 LOGIN 请求并解析登录响应。
 * 成功时将服务器分配的 session_id 写入 session_id 缓冲区并返回 ERR_OK；
 * 失败时输出错误提示并返回负错误码。
 */
int client_transport_login(ClientTransport *transport, const char *username,
                           char *session_id, size_t session_id_size);

/* 发送一行协议消息，返回 proto_send_line 的结果 */
int client_transport_send_line(ClientTransport *transport, const char *line);

/* 仅关闭 TCP 读写方向（用于发送失败后唤醒接收线程） */
void client_transport_shutdown(ClientTransport *transport);

/* 关闭 TCP Socket 并重置描述符 */
void client_transport_close(ClientTransport *transport);

#endif /* CHATROOM_CLIENT_TRANSPORT_H */
