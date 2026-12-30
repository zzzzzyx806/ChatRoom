#include "client_transport.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common.h"

int client_transport_open(ClientTransport *transport, const char *server_ip,
                          uint16_t port)
{
    if (transport == NULL || server_ip == NULL) {
        return ERR_INVALID_ARG;
    }
    transport->fd = -1;

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return ERR_SOCKET;
    }

    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(port);
    if (inet_pton(AF_INET, server_ip, &server_addr.sin_addr) != 1) {
        fprintf(stderr, "无效服务器地址: %s\n", server_ip);
        close(fd);
        return ERR_INVALID_ARG;
    }

    if (connect(fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("connect");
        close(fd);
        return ERR_SOCKET;
    }

    transport->fd = fd;
    proto_reader_init(&transport->reader, fd);
    return ERR_OK;
}

int client_transport_login(ClientTransport *transport, const char *username,
                           char *session_id, size_t session_id_size)
{
    if (transport == NULL || transport->fd < 0 || username == NULL ||
        session_id == NULL || session_id_size == 0) {
        return ERR_INVALID_ARG;
    }

    char frame[PROTO_MAX_LINE_LEN];
    char reply[PROTO_MAX_LINE_LEN];
    snprintf(frame, sizeof(frame), "%s|%s", PROTO_CMD_LOGIN, username);

    int rc = proto_send_line(transport->fd, frame);
    if (rc != ERR_OK) {
        fprintf(stderr, "发送登录请求失败 (%d)\n", rc);
        return rc;
    }

    rc = proto_recv_line(&transport->reader, reply, sizeof(reply));
    if (rc == 1 && strncmp(reply, PROTO_RESP_LOGIN_OK "|",
                           sizeof(PROTO_RESP_LOGIN_OK "|") - 1) == 0) {
        /* 保存登录成功后服务器分配的 session_id，用于 UDP 心跳验证 */
        const char *sid = reply + sizeof(PROTO_RESP_LOGIN_OK "|") - 1;
        if (sid[0] == '\0' || strlen(sid) >= session_id_size) {
            printf("登录响应中的 session_id 无效\n");
            return ERR_INVALID_PROTO;
        }
        snprintf(session_id, session_id_size, "%s", sid);
        return ERR_OK;
    }

    if (rc == 1 && strncmp(reply, PROTO_RESP_LOGIN_FAIL "|",
                           sizeof(PROTO_RESP_LOGIN_FAIL "|") - 1) == 0) {
        const char *reason = reply + sizeof(PROTO_RESP_LOGIN_FAIL "|") - 1;
        printf("登录失败: %s\n", reason);
        return ERR_UNKNOWN;
    }
    if (rc == 1 && strncmp(reply, PROTO_RESP_ERROR "|",
                           sizeof(PROTO_RESP_ERROR "|") - 1) == 0) {
        const char *reason = reply + sizeof(PROTO_RESP_ERROR "|") - 1;
        printf("连接被拒绝: %s\n", reason);
        return ERR_UNKNOWN;
    }
    if (rc == 0) {
        printf("服务器已关闭连接\n");
        return ERR_RECV;
    }
    if (rc == ERR_INVALID_PROTO) {
        printf("服务器登录响应格式错误\n");
        return rc;
    }

    printf("接收登录响应失败 (%d)\n", rc);
    return rc;
}

int client_transport_send_line(ClientTransport *transport, const char *line)
{
    if (transport == NULL || transport->fd < 0 || line == NULL) {
        return ERR_INVALID_ARG;
    }
    return proto_send_line(transport->fd, line);
}

void client_transport_shutdown(ClientTransport *transport)
{
    if (transport != NULL && transport->fd >= 0) {
        shutdown(transport->fd, SHUT_RDWR);
    }
}

void client_transport_close(ClientTransport *transport)
{
    if (transport != NULL && transport->fd >= 0) {
        close(transport->fd);
        transport->fd = -1;
    }
}
