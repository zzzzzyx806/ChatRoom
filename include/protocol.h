#ifndef CHATROOM_PROTOCOL_H
#define CHATROOM_PROTOCOL_H

#include <stddef.h>

#include "common.h"

/*
 * 统一文本协议：
 *   每条消息以 '\n' 结束，字段之间使用 '|' 分隔。
 *   格式：<类型>[|<字段1>[|<字段2>...]]\n
 *
 * 请求（客户端 -> 服务端）：
 *   LOGIN|Alice
 *   MSG|大家好
 *   PRIVATE|Bob|你好
 *   LIST
 *   QUIT
 *   HEARTBEAT|<session_id>             （UDP 心跳）
 *
 * 响应（服务端 -> 客户端）：
 *   LOGIN_OK|session_id
 *   LOGIN_FAIL|reason
 *   MSG|Alice|大家好
 *   PRIVATE|Alice|你好
 *   NOTICE|Alice_JOIN / NOTICE|Alice_LEAVE
 *   USERLIST|Alice,Bob
 *   HEARTBEAT_OK                      （UDP 心跳确认）
 *   BYE
 *   ERROR|<reason>
 */

#define PROTO_CMD_LOGIN     "LOGIN"
#define PROTO_CMD_MSG       "MSG"
#define PROTO_CMD_PRIVATE   "PRIVATE"
#define PROTO_CMD_LIST      "LIST"
#define PROTO_CMD_QUIT      "QUIT"
#define PROTO_CMD_HEARTBEAT "HEARTBEAT"

#define PROTO_RESP_LOGIN_OK     "LOGIN_OK"
#define PROTO_RESP_LOGIN_FAIL   "LOGIN_FAIL"
#define PROTO_RESP_MSG          "MSG"
#define PROTO_RESP_PRIVATE      "PRIVATE"
#define PROTO_RESP_NOTICE       "NOTICE"
#define PROTO_RESP_USERLIST     "USERLIST"
#define PROTO_RESP_HEARTBEAT_OK "HEARTBEAT_OK"
#define PROTO_RESP_ECHO         "ECHO"
#define PROTO_RESP_BYE          "BYE"
#define PROTO_RESP_ERROR        "ERROR"

/*
 * 行读取器：每个连接独立维护接收缓冲区，用于处理 TCP 粘包与拆包。
 * 一次 recv() 可能读到多条消息（粘包），一条消息也可能分散在多次 recv() 中（拆包）。
 */
typedef struct {
    int fd;
    char buf[PROTO_MAX_LINE_LEN];
    size_t len;
    int discarding; /* 正在丢弃一条超长消息，直到遇到 '\n' */
} LineReader;

void proto_reader_init(LineReader *reader, int fd);

/*
 * 读取一条完整消息（自动处理粘包/拆包），结果去掉末尾的 '\n'（以及 '\r'）并以 '\0' 结尾。
 * 返回值：
 *   1               成功读取一条消息
 *   0               对端关闭连接（EOF）
 *   ERR_RECV        接收失败
 *   ERR_INVALID_PROTO 消息超长或输出缓冲区不足（该条消息已被丢弃，可继续读取下一条）
 *   ERR_INVALID_ARG 参数非法
 */
int proto_recv_line(LineReader *reader, char *out, size_t out_size);

/*
 * 发送一条消息：自动在末尾追加 '\n'。
 * 返回值：ERR_OK 成功；ERR_SEND / ERR_INVALID_PROTO / ERR_INVALID_ARG 表示失败。
 */
int proto_send_line(int fd, const char *line);

/* 循环发送直到全部字节发出，处理部分发送和 EINTR。 */
int proto_send_all(int fd, const char *data, size_t len);

#endif /* CHATROOM_PROTOCOL_H */
