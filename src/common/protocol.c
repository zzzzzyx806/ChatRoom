#include "protocol.h"

#include <errno.h>
#include <string.h>
#include <sys/socket.h>

void proto_reader_init(LineReader *reader, int fd)
{
    if (reader == NULL) {
        return;
    }
    reader->fd = fd;
    reader->len = 0;
    reader->discarding = 0;
}

int proto_send_all(int fd, const char *data, size_t len)
{
    if (fd < 0 || data == NULL) {
        return ERR_INVALID_ARG;
    }

    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, data + sent, len - sent, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return ERR_SEND;
        }
        if (n == 0) {
            return ERR_SEND;
        }
        sent += (size_t)n;
    }
    return ERR_OK;
}

int proto_send_line(int fd, const char *line)
{
    if (fd < 0 || line == NULL) {
        return ERR_INVALID_ARG;
    }

    size_t len = strlen(line);
    if (len == 0) {
        return ERR_INVALID_ARG;
    }
    /* 预留结束符 '\n' 和字符串结尾 '\0' */
    if (len > PROTO_MAX_LINE_LEN - 2) {
        return ERR_INVALID_PROTO;
    }
    if (memchr(line, PROTO_MSG_END, len) != NULL) {
        return ERR_INVALID_PROTO;
    }

    char frame[PROTO_MAX_LINE_LEN];
    memcpy(frame, line, len);
    frame[len] = PROTO_MSG_END;

    return proto_send_all(fd, frame, len + 1);
}

int proto_recv_line(LineReader *reader, char *out, size_t out_size)
{
    if (reader == NULL || out == NULL || out_size == 0) {
        return ERR_INVALID_ARG;
    }

    for (;;) {
        char *nl = memchr(reader->buf, PROTO_MSG_END, reader->len);
        if (nl != NULL) {
            size_t line_len = (size_t)(nl - reader->buf);
            size_t consumed = line_len + 1;
            size_t copy_len = line_len;

            if (copy_len > 0 && reader->buf[copy_len - 1] == '\r') {
                copy_len--;
            }

            int too_long = reader->discarding || copy_len >= out_size;
            if (!too_long) {
                memcpy(out, reader->buf, copy_len);
                out[copy_len] = '\0';
            } else {
                out[0] = '\0';
            }

            /* 保留缓冲区中剩余的后续消息，处理粘包 */
            reader->len -= consumed;
            if (reader->len > 0) {
                memmove(reader->buf, reader->buf + consumed, reader->len);
            }
            reader->discarding = 0;

            return too_long ? ERR_INVALID_PROTO : 1;
        }

        /* 缓冲区已满仍无 '\n'：该行过长，丢弃直到遇到下一条 '\n' */
        if (reader->len == sizeof(reader->buf)) {
            reader->len = 0;
            reader->discarding = 1;
        }

        ssize_t n = recv(reader->fd, reader->buf + reader->len,
                         sizeof(reader->buf) - reader->len, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return ERR_RECV;
        }
        if (n == 0) {
            /* 对端关闭连接；未以 '\n' 结尾的残留数据被忽略 */
            return 0;
        }
        reader->len += (size_t)n;
    }
}
