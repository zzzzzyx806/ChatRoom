#ifndef CHATROOM_COMMON_H
#define CHATROOM_COMMON_H

#include <stdint.h>

/*
 * 公共定义：
 *   - 容量与长度宏
 *   - 网络端口与协议分隔符
 *   - 心跳与掉线检测时间参数
 *   - 统一错误码
 */

/* ========================= 容量与长度 ========================= */

#define MAX_CLIENTS          10     /* 最大连接数/在线客户端数 */
#define MAX_USERNAME_LEN     32     /* 用户名缓冲区大小（含 '\0'） */
#define MAX_SESSION_ID_LEN   64     /* 会话标识缓冲区大小（含 '\0'） */
#define MAX_MSG_CONTENT_LEN  1024   /* 聊天内容缓冲区大小（含 '\0'） */
#define MSG_QUEUE_SIZE       100    /* 消息队列容量 */
#define PROTO_MAX_LINE_LEN   2048   /* 单条协议消息最大长度（含 '\0'） */

/* ========================= 网络配置 ========================= */

#define SERVER_IP            "0.0.0.0"
#define TCP_PORT             9000   /* TCP 业务端口：登录、聊天、私聊、查询、退出 */
#define UDP_PORT             9001   /* UDP 心跳端口 */
#define LISTEN_BACKLOG       50

/* ========================= 协议分隔符 ========================= */

/* TCP 文本协议以换行符作为消息结束标记，例如 "LOGIN|Alice\n" */
#define PROTO_MSG_END        '\n'
#define PROTO_MSG_END_STR    "\n"
#define PROTO_FIELD_SEP      '|'

/* ========================= 多进程监控配置 ========================= */

#define CHILD_MAX_RESTARTS            3   /* 工作子进程最大自动重启次数 */
#define CHILD_RESTART_INTERVAL_SEC    2   /* 重启等待间隔（秒） */

/* ========================= 心跳与掉线检测 ========================= */

#define HEARTBEAT_INTERVAL_SEC         5   /* 客户端心跳发送周期（秒） */
#define HEARTBEAT_CHECK_INTERVAL_SEC   2   /* 服务端心跳检查周期（秒） */
#define HEARTBEAT_TIMEOUT_SEC          15  /* 超过该时间无心跳标记为 SUSPECT */
#define HEARTBEAT_GRACE_SEC            10  /* SUSPECT 后的宽限期，仍无心跳标记为 OFFLINE */

/* ========================= 统一错误码 ========================= */

typedef enum {
    ERR_OK              = 0,    /* 成功 */
    ERR_INVALID_ARG     = -1,   /* 参数非法 */
    ERR_NO_MEMORY       = -2,   /* 内存不足 */
    ERR_SOCKET          = -3,   /* socket() 失败 */
    ERR_BIND            = -4,   /* bind() 失败 */
    ERR_LISTEN          = -5,   /* listen() 失败 */
    ERR_ACCEPT          = -6,   /* accept() 失败 */
    ERR_SEND            = -7,   /* send()/sendto() 失败 */
    ERR_RECV            = -8,   /* recv()/recvfrom() 失败 */
    ERR_TIMEOUT         = -9,   /* 操作超时 */
    ERR_CLIENT_FULL     = -10,  /* 在线用户已满 */
    ERR_USER_EXISTS     = -11,  /* 用户名已存在或重复登录 */
    ERR_USER_NOT_FOUND  = -12,  /* 用户不存在或已离线 */
    ERR_INVALID_SESSION = -13,  /* 会话标识无效 */
    ERR_INVALID_PROTO   = -14,  /* 协议格式错误 */
    ERR_QUEUE_FULL      = -15,  /* 消息队列已满 */
    ERR_QUEUE_EMPTY     = -16,  /* 消息队列为空 */
    ERR_THREAD          = -17,  /* 线程创建或回收失败 */
    ERR_IO              = -18,  /* 文件 I/O 失败 */
    ERR_SHUTDOWN        = -19,  /* 服务正在关闭 */
    ERR_MUTEX           = -20,  /* 互斥锁初始化/销毁失败 */
    ERR_UNKNOWN         = -99   /* 未知错误 */
} ErrorCode;

/* 返回 CLOCK_MONOTONIC 单调时钟毫秒数，失败返回 -1（用于心跳时间计算） */
int64_t monotonic_now_ms(void);

#endif /* CHATROOM_COMMON_H */
