CC       := gcc
CFLAGS   := -Wall -Wextra -g -std=gnu11 -pthread -Iinclude
LDFLAGS  := -pthread

SERVER_BIN  := chat_server
CLIENT_BIN  := chat_client

SERVER_SRCS := src/main.c $(wildcard src/server/*.c) $(wildcard src/common/*.c)
CLIENT_SRCS := $(wildcard src/client/*.c) $(wildcard src/common/*.c)

.PHONY: all server client clean

all: server client

server: $(SERVER_BIN)

client: $(CLIENT_BIN)

$(SERVER_BIN): $(SERVER_SRCS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(CLIENT_BIN): $(CLIENT_SRCS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

clean:
	rm -f $(SERVER_BIN) $(CLIENT_BIN)
