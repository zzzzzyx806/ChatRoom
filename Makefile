CC       := gcc
CFLAGS   := -Wall -Wextra -g -std=gnu11 -pthread -Iinclude
LDFLAGS  := -pthread

BUILD_DIR := build
OBJ_DIR   := $(BUILD_DIR)/obj

SERVER_BIN := chat_server
CLIENT_BIN := chat_client

# 公共协议与通用基础模块（服务端与客户端共用）
PROTOCOL_SRCS := src/common/protocol.c

# 服务端公共模块：客户端注册表、消息发送、心跳状态、消息队列、单调时钟
SERVER_COMMON_SRCS := \
	src/common/client_registry.c \
	src/common/client_messaging.c \
	src/common/client_heartbeat.c \
	src/common/message_queue.c \
	src/common/time_util.c

# 服务端进程入口与主进程监督模块
SERVER_ENTRY_SRCS := \
	src/main.c \
	src/server/server_supervisor.c

# 服务端业务模块：TCP 监听/会话/命令分发、事件发布、UDP 心跳接收/监控、广播、日志
SERVER_MODULE_SRCS := \
	src/server/chat_core.c \
	src/server/tcp_server.c \
	src/server/tcp_listener.c \
	src/server/tcp_client_session.c \
	src/server/server_command_dispatcher.c \
	src/server/server_event_publisher.c \
	src/server/udp_server.c \
	src/server/udp_heartbeat_receiver.c \
	src/server/heartbeat_monitor.c \
	src/server/broadcast_worker.c \
	src/server/logger.c

# 客户端模块：入口、传输、连接状态、接收线程、消息显示、命令解析/执行、终端输出、UDP 心跳
CLIENT_MODULE_SRCS := \
	src/client/main.c \
	src/client/client_transport.c \
	src/client/client_connection_state.c \
	src/client/tcp_receiver.c \
	src/client/server_message_printer.c \
	src/client/client_command_parser.c \
	src/client/client_command_runner.c \
	src/client/terminal_output.c \
	src/client/udp_heartbeat.c

SERVER_SRCS := $(SERVER_ENTRY_SRCS) $(SERVER_MODULE_SRCS) $(SERVER_COMMON_SRCS) $(PROTOCOL_SRCS)
CLIENT_SRCS := $(CLIENT_MODULE_SRCS) $(PROTOCOL_SRCS)

# 分模块编译：每个 .c 对应 build/obj 下独立的 .o
SERVER_OBJS := $(patsubst src/%.c,$(OBJ_DIR)/%.o,$(SERVER_SRCS))
CLIENT_OBJS := $(patsubst src/%.c,$(OBJ_DIR)/%.o,$(CLIENT_SRCS))

# 头文件依赖文件由 gcc -MMD -MP 自动生成
DEPS := $(sort $(SERVER_OBJS:.o=.d) $(CLIENT_OBJS:.o=.d))

.PHONY: all server client clean

all: $(SERVER_BIN) $(CLIENT_BIN)

server: $(SERVER_BIN)

client: $(CLIENT_BIN)

# 通用模块编译规则：自动创建目录并生成头文件依赖
$(OBJ_DIR)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(SERVER_BIN): $(SERVER_OBJS)
	$(CC) $(LDFLAGS) $^ -o $@

$(CLIENT_BIN): $(CLIENT_OBJS)
	$(CC) $(LDFLAGS) $^ -o $@

clean:
	rm -rf $(BUILD_DIR) $(SERVER_BIN) $(CLIENT_BIN)

-include $(DEPS)
