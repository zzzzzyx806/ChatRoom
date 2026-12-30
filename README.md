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
│   ├── common.h                      公共宏、错误码、端口、协议分隔符
│   ├── protocol.h                    文本协议定义与 LineReader（粘包/拆包处理）
│   ├── message_queue.h               消息队列与 ChatMessage 定义
│   ├── logger.h                      日志线程与跨进程生命周期日志接口
│   ├── chat_core.h                   工作子进程核心入口
│   ├── server_context.h              服务端共享上下文（注册表 + 双队列）
│   ├── server_supervisor.h           主进程 fork/waitpid/重启/信号监督接口
│   ├── client_registry.h             客户端注册表：连接计数、登录注销、在线查询
│   ├── client_messaging.h            客户端消息发送：定向发送与广播
│   ├── client_heartbeat.h            客户端心跳状态更新与超时检查
│   ├── tcp_server.h                  TCP 服务端生命周期编排接口
│   ├── tcp_listener.h                TCP 监听 Socket 与 accept 循环
│   ├── tcp_client_session.h          TCP 客户端会话线程（登录握手与断开清理）
│   ├── server_command_dispatcher.h   已登录命令分发（LIST/MSG/PRIVATE）
│   ├── server_event_publisher.h      事件同时发布到广播队列与日志队列
│   ├── broadcast_worker.h            广播线程
│   ├── udp_server.h                  UDP 模块生命周期接口
│   ├── udp_heartbeat_receiver.h      UDP 心跳接收线程
│   ├── heartbeat_monitor.h           心跳超时检测线程
│   ├── client_transport.h            客户端 TCP 连接、登录握手与发送
│   ├── client_connection_state.h     客户端连接状态（互斥锁 + 条件变量）
│   ├── tcp_receiver.h                客户端 TCP 接收线程
│   ├── server_message_printer.h      客户端服务器消息格式化显示
│   ├── client_command_parser.h       客户端命令纯解析
│   ├── client_command_runner.h       客户端命令执行与协议发送
│   ├── terminal_output.h             客户端终端行级互斥输出与提示符
│   └── udp_heartbeat.h               客户端 UDP 心跳线程
├── src/
│   ├── main.c                        服务端入口（参数解析后交由监督模块）
│   ├── server/
│   │   ├── server_supervisor.c       主进程监督：fork/waitpid/重启/信号/生命周期日志
│   │   ├── chat_core.c               工作子进程入口
│   │   ├── tcp_server.c              TCP 服务端资源初始化与回收编排
│   │   ├── tcp_listener.c            监听 Socket、accept 循环与连接上限
│   │   ├── tcp_client_session.c      客户端会话、登录握手、断开清理
│   │   ├── server_command_dispatcher.c 已登录业务命令处理
│   │   ├── server_event_publisher.c  双队列事件发布
│   │   ├── broadcast_worker.c        广播线程
│   │   ├── udp_server.c              UDP Socket 创建、线程启停与资源回收
│   │   ├── udp_heartbeat_receiver.c  UDP 心跳接收与 session_id 验证
│   │   ├── heartbeat_monitor.c       心跳检测与疑似/离线事件入队
│   │   └── logger.c                  日志线程与日志落盘
│   ├── client/
│   │   ├── main.c                    客户端入口、主循环与线程生命周期
│   │   ├── client_transport.c        TCP 连接、登录握手与发送
│   │   ├── client_connection_state.c 连接状态同步
│   │   ├── tcp_receiver.c            TCP 接收线程
│   │   ├── server_message_printer.c  服务器消息格式化显示
│   │   ├── client_command_parser.c   客户端命令解析
│   │   ├── client_command_runner.c   客户端命令执行与本地提示
│   │   ├── terminal_output.c         终端行级互斥输出与提示符
│   │   └── udp_heartbeat.c           客户端 UDP 心跳线程
│   └── common/
│       ├── protocol.c                文本协议行读写
│       ├── client_registry.c         用户注册表与登录/注销/查询
│       ├── client_messaging.c        定向发送与广播
│       ├── client_heartbeat.c        心跳更新与超时状态迁移
│       ├── message_queue.c           循环消息队列同步实现
│       └── time_util.c               CLOCK_MONOTONIC 毫秒时间
├── scripts/
│   ├── start.sh          启动服务器（PID 文件、重复启动检查）
│   ├── stop.sh           停止服务器（优雅退出、超时强制终止、清理 PID）
│   └── status.sh         查看服务器运行状态（PID 文件校验）
├── logs/                 运行日志目录（chatroom.log、server_stdout.log、chat_server.pid）
├── build/                编译中间文件目录（.o 与 .d 头文件依赖，make clean 清理）
├── Makefile              分模块编译、头文件依赖、pthread 链接、make all/clean
└── README.md
```

### 模块依赖约定

所有头文件按职责拆分，依赖保持单向，不存在循环依赖：

- **公共基础层**：`common.h` → `protocol.h` / `message_queue.h`；`client_registry.h` 依赖基础类型与 `common.h`；`client_messaging.h`、`client_heartbeat.h` 仅依赖 `client_registry.h`。
- **服务端上下文与事件**：`server_context.h` 组合 `client_registry.h` 与 `message_queue.h`；`server_event_publisher.h` 仅依赖 `server_context.h`。
- **服务端 TCP 分层**：`tcp_listener.c` 负责 accept 并调用 `tcp_client_session_start()`；`tcp_client_session.c` 负责登录与连接生命周期，并将已登录命令委托给 `server_command_dispatcher.c`；`tcp_server.c` 仅做整体资源编排。
- **服务端 UDP 分层**：`udp_server.c` 仅负责 Socket 与线程生命周期；`udp_heartbeat_receiver.c` 负责接收与校验；`heartbeat_monitor.c` 负责超时检测与事件入队。
- **客户端分层**：`client_transport` 负责连接/登录/发送；`client_connection_state` 负责线程间状态同步；`tcp_receiver` 与 `server_message_printer` 负责接收与显示；`client_command_parser` 只做纯解析，`client_command_runner` 负责校验、发送与本地提示；`terminal_output` 统一终端互斥输出；`udp_heartbeat` 独立管理 UDP 心跳。

## 公共约定（见 `include/common.h`）

| 项目 | 取值 | 说明 |
| --- | --- | --- |
| `MAX_CLIENTS` | 10 | 最大连接数/在线客户端数 |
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
make            # make all：同时构建 chat_server 与 chat_client
make server     # 仅构建服务端
make client     # 仅构建客户端
make clean      # 清理 build/、chat_server 与 chat_client
```

Makefile 采用分模块编译：每个 `.c` 生成 `build/obj/` 下对应的 `.o`；编译时使用 `-MMD -MP` 自动生成头文件依赖（`.d` 文件），修改头文件后 `make` 会自动重编译受影响的模块；连接阶段使用 `-pthread` 链接 pthread 库。

## 运行（Phase 4 聊天室核心业务）

```bash
./chat_server [port]                    # 默认监听 TCP 9000，最大连接数 10
./chat_client [ip] [port] [username]    # 默认连接 127.0.0.1:9000；未提供 username 时会提示输入
```

客户端连接后先发送 `LOGIN|<username>` 完成登录：

- 成功：服务器回复 `LOGIN_OK|<session_id>`，并向其他在线用户广播 `NOTICE|<username>_JOIN`
- 重复用户名：服务器回复 `LOGIN_FAIL|USERNAME_EXISTS`，客户端提示登录失败并退出
- 连接数已满（10 个）：服务器回复 `ERROR|SERVER_FULL` 并关闭连接

登录后客户端主线程负责输入发送，TCP 接收线程异步接收并显示服务器推送消息：

| 操作 | 客户端发送 | 服务端响应 |
| --- | --- | --- |
| 群聊 | `MSG|<内容>`（客户端直接输入普通文本会自动包装） | 向所有在线用户（含发送者）广播 `MSG|<发送者>|<内容>` |
| 私聊 | `PRIVATE|<目标用户>|<内容>` | 仅目标用户收到 `PRIVATE|<发送者>|<内容>` |
| 查询在线用户 | `LIST` | 回复 `USERLIST|<用户1>,<用户2>,...` |
| 退出 | `QUIT`（或输入 `quit` / EOF） | 回复 `BYE`，并向其他在线用户广播 `NOTICE|<username>_LEAVE` |

非法消息处理（不影响连接继续使用）：

- 未知命令：`ERROR|UNKNOWN_COMMAND`
- 格式错误（如 `MSG|` 空内容、`PRIVATE|Bob` 缺少内容）：`ERROR|INVALID_FORMAT`
- 私聊目标不在线：`ERROR|USER_NOT_FOUND`
- 未登录发送业务消息：`ERROR|NOT_LOGGED_IN`
- 超长消息（超过 2046 字节）：`ERROR|LINE_TOO_LONG`

## 并发模型与日志（Phase 5）

- **客户端处理线程**：解析请求并将事件写入队列，不直接进行群聊/私聊/上下线通知的网络发送
- **广播队列 + 广播线程**：`MessageQueue`（容量 100 的循环队列，`pthread_mutex_t` + `not_empty`/`not_full` 条件变量）；广播线程从队列取出 `ChatMessage`，查找目标用户（群聊广播 / 私聊按用户名定向 / 上下线通知），通过每个客户端的 `send_mutex` 保证并发发送不交错；发送失败写入日志队列
- **日志队列 + 日志线程**：日志线程从独立日志队列读取事件，追加写入 `logs/chatroom.log`（每次写入后刷新），记录聊天记录、上线记录、下线记录和系统事件
- **队列同步语义**：队列满时生产者等待 `not_full`，队列空时消费者等待 `not_empty`，入队/出队调用 `pthread_cond_signal` 唤醒对方；退出时 `message_queue_shutdown()` 使用 `pthread_cond_broadcast` 唤醒所有阻塞线程，待线程 `pthread_join` 后再销毁同步对象
- 服务端启动后会在当前工作目录创建 `logs/` 并写入 `chatroom.log`

## 多进程架构（Phase 6）

```text
主进程 main()                        工作子进程 chat_core()
  ├── fork() 创建子进程               ├── 初始化用户管理器/广播队列/日志队列
  ├── waitpid() 监控子进程            ├── 创建广播/日志/UDP 接收/心跳检测/TCP 监听线程
  ├── 正常退出判断（exit=0 不重启）    └── tcp_server_run() 持续服务
  ├── 异常退出判断（非 0 退出/信号终止）
  ├── 等待 2 秒后自动重启（最多 3 次）
  └── 处理 SIGINT / SIGTERM：转发 SIGTERM 给子进程，回收后正常退出
```

- 主进程在 `fork()` 之前不创建任何线程，所有服务线程都在子进程中创建
- 子进程异常退出（如被 `kill -9`）后，主进程按 `CHILD_RESTART_INTERVAL_SEC=2` 秒间隔自动重启，累计达到 `CHILD_MAX_RESTARTS=3` 次后放弃并返回失败
- 收到 `SIGINT`（Ctrl+C）或 `SIGTERM` 时，主进程终止并回收子进程后正常退出，不触发重启

## UDP 心跳与掉线检测（Phase 7 / 6.1~6.3）

- **服务端 UDP 模块**：`udp_server.c` 负责创建 UDP Socket、绑定 `UDP_PORT=9001` 并启停两个线程；`udp_heartbeat_receiver.c` 的接收线程使用 `recvfrom()` 接收 `HEARTBEAT|<session_id>`，通过 `client_heartbeat_update()` 验证 `session_id`，更新该用户最后心跳时间（`CLOCK_MONOTONIC` 毫秒）、保存客户端 UDP 地址并回复 `HEARTBEAT_OK`；无效 `session_id` 或非法格式心跳直接忽略
- **心跳检测线程** `heartbeat_monitor.c`：每 `HEARTBEAT_CHECK_INTERVAL_SEC=2` 秒调用 `client_heartbeat_check()` 检查在线用户；超过 `HEARTBEAT_TIMEOUT_SEC=15` 秒无心跳标记为疑似掉线并记录系统日志；再经过 `HEARTBEAT_GRACE_SEC=10` 秒宽限期仍无心跳则确认离线，清理用户槽位、`shutdown` 该用户 TCP 连接，并将 `CHAT_MSG_LOGOUT_ABNORMAL` 离线事件放入广播队列与日志队列，向其他在线用户广播 `NOTICE|<username>_LEAVE`
- **客户端 UDP 模块** `udp_heartbeat.c`：登录成功后从 `LOGIN_OK|<session_id>` 提取 `session_id`，创建独立 UDP Socket 与心跳线程，立即发送一次心跳，之后每 `HEARTBEAT_INTERVAL_SEC=5` 秒发送一次；退出时设置 `running` 退出标志，`pthread_join` 回收心跳线程后关闭 UDP Socket
- **防重复下线事件**：TCP 处理线程发现用户已被心跳检测清理时不会再次广播下线通知

## 客户端交互完善（Phase 8）

客户端主线程、TCP 接收线程、UDP 心跳线程全部通过 `terminal_output.c` 的行级互斥输出终端内容，避免多线程同时打印造成一行消息交错；交互式终端下维护 `> ` 提示符。客户端命令由 `client_command_parser.c` 纯解析、`client_command_runner.c` 执行发送与本地提示，`client_transport.c` 负责连接、登录握手与协议发送。

| 客户端命令 | 功能 | 实际发送协议 |
| --- | --- | --- |
| `/list` | 查看在线用户 | `LIST` |
| `/all <内容>` | 发送群聊消息 | `MSG|<内容>` |
| `/to <用户名> <内容>` | 发送私聊消息（本地显示 `[私聊 -> 用户名] 内容` 回显） | `PRIVATE|<用户名>|<内容>` |
| `/quit` | 退出聊天室 | `QUIT` |
| `/help` | 显示帮助 | 仅本地输出 |

同时兼容旧命令：普通文本自动作为群聊、`MSG|<内容>`、`PRIVATE|<用户名>|<内容>`、`LIST`、`quit`、`QUIT`；以 `/` 开头的未知命令仅在本地提示错误，不会发送到服务器。

**线程退出同步与异常断开处理**：
- TCP 接收线程使用互斥锁 + 条件变量维护 `connected` / `local_quit` 状态，收到 `BYE` 或连接关闭时置位状态并 `pthread_cond_broadcast` 唤醒
- 主线程使用带 200ms 超时的 `poll()` 等待标准输入，期间周期性检查连接状态；服务器异常断开时可在约 0.2 秒内退出，不会阻塞在 `fgets()` 上
- 退出流程：停止 UDP 心跳线程（`pthread_join` 并关闭 UDP Socket）→ `pthread_join` 回收 TCP 接收线程 → 关闭 TCP Socket → 销毁互斥锁/条件变量
- 服务器异常断开时客户端打印 `[连接] 服务器异常断开，连接已关闭`，清理所有线程后以非 0 状态退出

## Shell 脚本与生命周期日志（Phase 9）

Shell 脚本位于 `scripts/`，在项目根目录下运行（Windows 检出如无执行权限，先执行 `chmod +x scripts/*.sh`）：

```bash
./scripts/start.sh [port]   # 启动服务器（默认端口 9000），PID 写入 logs/chat_server.pid
./scripts/status.sh         # 查看主进程与工作子进程状态
./scripts/stop.sh           # 发送 SIGTERM 优雅停止，超时强制终止并清理 PID 文件
```

- **PID 文件**：`logs/chat_server.pid` 记录主进程 PID
- **重复启动处理**：`start.sh` 发现 PID 文件对应进程仍在运行时拒绝启动并提示已运行；PID 文件过期时自动清理后启动
- **状态查看**：`status.sh` 校验 `/proc/<pid>/comm` 为 `chat_server`，并显示主进程/工作子进程 PID；PID 文件不存在、损坏或过期返回非 0
- **停止处理**：`stop.sh` 优先 `SIGTERM` 优雅停止（主进程转发 `SIGTERM` 给工作子进程并回收），等待超时后强制终止并清理残留子进程，最后删除 PID 文件

日志文件 `logs/chatroom.log` 统一记录：

| 事件 | 日志标记 | 示例 |
| --- | --- | --- |
| 服务器启动/关闭 | `[系统]` | `服务器启动: 主进程 pid=..., TCP 端口=..., UDP 端口=9001` / `服务器关闭: 主进程 pid=... 收到停止信号...` |
| 工作子进程启动/退出 | `[系统]` | `工作子进程启动: pid=...` / `工作子进程异常退出: pid=..., signal=9 (Killed)` / `工作子进程自动重启: 第 1/3 次，等待 2 秒` |
| 用户登录 | `[上线]` | `用户 Alice 上线` |
| 用户正常退出 | `[下线]` | `用户 Bob 下线` |
| 用户异常掉线 | `[异常掉线]` | `用户 Bob 异常掉线`（心跳超时或 TCP 连接未发送 QUIT 直接断开） |
| 群聊/私聊消息 | `[群聊]` / `[私聊]` | `[群聊] Alice: 内容` / `[私聊] Alice -> Bob: 内容` |
| 服务端系统事件 | `[系统]` | 心跳疑似掉线、私聊发送失败等 |

主进程通过 `logger_append_system()` 使用 `O_APPEND` 单次 `write` 直接追加跨进程生命周期日志；客户端/服务端业务日志仍由日志线程消费日志队列写入。

## 当前进度

- Phase 1：项目初始化完成（目录骨架、公共定义、Makefile、README）。
- Phase 2：TCP 基础通信完成（服务端 socket/bind/listen/accept/recv/send 与断开处理；客户端 socket/connect/fgets/send/recv 与主动退出；基于 `\n` 分帧的完整消息读取，支持粘包、拆包与超长行丢弃）。
- Phase 3：TCP 多客户端并发完成（TCP 监听线程 + 每连接一个客户端处理线程，线程 detached 自动回收；`ClientArg` 线程参数结构体；线程安全用户管理器实现连接数统计、最大 10 连接限制、重复用户名检测；主动退出与异常断开的统一清理）。
- Phase 4：聊天室核心业务完成（用户登录/退出、群聊广播、定向私聊、在线用户列表、上线/下线通知、服务端识别发送者与私聊目标、非法消息错误处理；客户端增加 TCP 接收线程实现异步接收）。
- Phase 5：消息队列与线程同步完成（`ChatMessage`/`MessageQueue` 循环队列，队列满/空阻塞处理，`pthread_mutex_t` + 条件变量同步，`pthread_cond_signal` 唤醒消费/生产，`pthread_cond_broadcast` 退出唤醒；广播队列与广播线程完成目标查找、定向/广播发送与失败日志；日志队列与日志线程完成聊天记录、上线/下线记录落盘）。
- Phase 6：多进程架构完成（主进程 `fork()` 创建工作子进程执行 `chat_core()`；`waitpid()` 监控并区分正常/异常退出；异常退出按间隔自动重启并限制重启次数；捕获 `SIGINT`/`SIGTERM` 终止回收子进程后正常退出；先创建子进程再在子进程内创建线程）。
- Phase 7：UDP 心跳与掉线检测完成（服务端 UDP Socket 绑定 9001、UDP 接收线程解析并验证 `session_id` 心跳、更新 `CLOCK_MONOTONIC` 最后心跳时间并保存客户端 UDP 地址；心跳检测线程每 2 秒检查，超 15 秒标记疑似掉线、再宽限 10 秒确认离线并清理用户，通过广播队列通知其他在线用户；客户端登录后启动 UDP 心跳线程每 5 秒发送心跳，退出时置位退出标志、回收线程并关闭 UDP Socket）。
- Phase 8：客户端完善完成（主线程命令交互，TCP 接收线程与 UDP 心跳线程；支持 `/list`、`/all <内容>`、`/to <用户名> <内容>`、`/quit`、`/help` 命令并兼容旧命令；通过 `terminal_output.c` 互斥锁统一主线程/接收线程/心跳线程的终端行级输出；连接状态使用互斥锁 + 条件变量同步，主线程使用 `poll()` 超时检测服务器异常断开并快速退出；退出时按顺序停止 UDP 线程、join TCP 接收线程并回收资源）。
- Phase 9：日志、Shell 与 Makefile 完成（`start.sh`/`stop.sh`/`status.sh` 实现启动、停止、状态查看与 PID 文件管理，处理重复启动和过期 PID；日志记录服务器启动/关闭、工作子进程异常退出与自动重启、用户登录/正常退出/异常掉线、群聊与私聊消息；Makefile 实现分模块编译、`-MMD -MP` 头文件依赖、pthread 链接、`all`/`clean` 目标）。
- 模块化重构：按单一职责拆分原有大文件（`tcp_server.c`、`udp_server.c`、`client_manager.c`、`src/main.c`、客户端 `main.c`），服务端拆分为监督、TCP 监听/会话/命令分发、UDP 接收/心跳监控、注册表/消息发送/心跳状态、事件发布与广播模块；客户端拆分为传输、连接状态、接收、消息显示、命令解析/执行、终端输出与 UDP 心跳模块；删除未使用占位头文件，依赖单向无循环；Makefile 与 README 同步更新，完整回归测试通过。
