CC       := gcc
CFLAGS   := -Wall -Wextra -g -std=gnu11 -pthread -Iinclude
LDFLAGS  := -pthread

BUILD_DIR := build
OBJ_DIR   := $(BUILD_DIR)/obj

SERVER_BIN := chat_server
CLIENT_BIN := chat_client

# 公共协议模块（服务端与客户端共用）
PROTOCOL_SRCS := src/common/protocol.c

# 服务端公共模块：用户管理、消息队列、CLOCK_MONOTONIC 时间工具
SERVER_COMMON_SRCS := \
	src/common/client_manager.c \
	src/common/message_queue.c \
	src/common/time_util.c

# 服务端主进程与各服务模块
SERVER_MODULE_SRCS := \
	src/main.c \
	src/server/chat_core.c \
	src/server/tcp_server.c \
	src/server/udp_server.c \
	src/server/broadcast.c \
	src/server/logger.c

# 客户端主线程、UDP 心跳与终端输出模块
CLIENT_MODULE_SRCS := \
	src/client/main.c \
	src/client/udp_client.c \
	src/client/client_ui.c

SERVER_SRCS := $(SERVER_MODULE_SRCS) $(SERVER_COMMON_SRCS) $(PROTOCOL_SRCS)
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
