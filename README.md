# ChatRoom

基于 Linux POSIX API 的多进程、多线程网络聊天室课程设计。

- 进程架构：`main` 主进程 + `chat_core` 工作子进程（主进程负责监控与异常重启）
- 网络通信：TCP（登录、群聊、私聊、在线用户查询、退出）+ UDP（心跳与掉线检测）
- 服务端：TCP 监听、UDP 心跳接收、心跳检测、消息广播、日志记录 5 类固定线程 + 动态客户端处理线程
- 客户端：主线程（输入/发送）+ TCP 接收线程 + UDP 心跳线程
- 同步机制：互斥锁、条件变量、循环消息队列（广播队列与日志队列独立）

## 目录结构

```plaintext
ChatRoom/
├── include/
│   ├── common.h          公共宏、错误码、端口、协议分隔符
│   ├── server.h          服务端核心接口
│   ├── client.h          客户端接口
│   ├── tcp_server.h      TCP 监听与客户端处理线程
│   ├── udp_server.h      UDP 心跳接收与心跳检测线程
│   ├── client_manager.h  用户管理模块
│   ├── message_queue.h   消息队列模块
│   ├── thread.h          线程 Matrix 管理
│   ├── sync.h            互斥锁/条件变量封装
│   └── logger.h          日志模块
├── src/
│   ├── main.c            服务端入口
│   ├── server/           服务端实现
│   ├── client/           客户端实现
│   └── common/           公共模块实现
├── scripts/              启动/测试脚本
├── logs/                 运行日志目录
├── Makefile
└── README.md
```

## 公共约定（见 `include/common.h`）

| 项目 | 取值 | 说明 |
| --- | --- | --- |
| `MAX_CLIENTS` | 50 | 最大在线客户端数 |
| `MAX_USERNAME_LEN` | 32 | 用户名缓冲区大小（含 `\0`） |
| `MAX_SESSION_ID_LEN` | 64 | 会话标识缓冲区大小（含 `\0`） |
| `MAX_MSG_CONTENT_LEN` | 1024 | 聊天内容缓冲区大小（含 `\0`） |
| `MSG_QUEUE_SIZE` | 100 | 消息队列容量 |
| `PROTO_MAX_LINE_LEN` | 2048 | 单条协议消息最大长度（含 `\0`） |
| `TCP_PORT` | 9000 | TCP 业务端口 |
| `UDP_PORT` | 9001 | UDP 心跳端口 |
| `PROTO_MSG_END` | `'\n'` | TCP 文本协议消息结束标记，如 `LOGIN\|Alice\n` |
| `HEARTBEAT_INTERVAL_SEC` | 5 | 客户端心跳周期 |
| `HEARTBEAT_CHECK_INTERVAL_SEC` | 2 | 服务端心跳检查周期 |
| `HEARTBEAT_TIMEOUT_SEC` | 15 | 超过该时间无心跳标记为 `SUSPECT` |
| `HEARTBEAT_GRACE_SEC` | 10 | 宽限期后仍无心跳标记为 `OFFLINE` |

统一错误码定义在 `include/common.h` 的 `ErrorCode` 枚举中，`ERR_OK = 0`，其余错误均为负值。

## 构建

```bash
make            # 同时构建 chat_server 与 chat_client
make server     # 仅构建服务端
make client     # 仅构建客户端
make clean      # 清理可执行文件
```

## 当前进度

Phase 1：项目初始化完成（目录骨架、公共定义、Makefile、README）。各模块接口与实现将在后续阶段逐步补充。
