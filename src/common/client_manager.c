#include "client_manager.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>

#include "protocol.h"

static int generate_session_id(char *out, size_t out_size)
{
    if (out == NULL || out_size < 33) {
        return ERR_INVALID_ARG;
    }

    unsigned char bytes[16];
    size_t got = 0;
    while (got < sizeof(bytes)) {
        ssize_t n = getrandom(bytes + got, sizeof(bytes) - got, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return ERR_UNKNOWN;
        }
        got += (size_t)n;
    }

    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < sizeof(bytes); i++) {
        out[i * 2] = hex[bytes[i] >> 4];
        out[i * 2 + 1] = hex[bytes[i] & 0x0f];
    }
    out[sizeof(bytes) * 2] = '\0';
    return ERR_OK;
}

static int is_valid_username(const char *username)
{
    if (username == NULL) {
        return 0;
    }
    size_t len = strlen(username);
    if (len == 0 || len >= MAX_USERNAME_LEN) {
        return 0;
    }
    /* 用户名不能包含协议分隔符或空白字符 */
    for (size_t i = 0; i < len; i++) {
        char ch = username[i];
        if (ch == PROTO_FIELD_SEP || ch == ' ' || ch == '\t' ||
            ch == '\r' || ch == '\n') {
            return 0;
        }
    }
    return 1;
}

int client_manager_init(ClientManager *manager)
{
    if (manager == NULL) {
        return ERR_INVALID_ARG;
    }
    memset(manager, 0, sizeof(*manager));
    if (pthread_mutex_init(&manager->mutex, NULL) != 0) {
        return ERR_MUTEX;
    }
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (pthread_mutex_init(&manager->clients[i].send_mutex, NULL) != 0) {
            for (int j = 0; j < i; j++) {
                pthread_mutex_destroy(&manager->clients[j].send_mutex);
            }
            pthread_mutex_destroy(&manager->mutex);
            return ERR_MUTEX;
        }
        manager->clients[i].client_fd = -1;
    }
    return ERR_OK;
}

void client_manager_destroy(ClientManager *manager)
{
    if (manager == NULL) {
        return;
    }
    for (int i = 0; i < MAX_CLIENTS; i++) {
        pthread_mutex_destroy(&manager->clients[i].send_mutex);
    }
    pthread_mutex_destroy(&manager->mutex);
    memset(manager, 0, sizeof(*manager));
}

int client_manager_acquire_connection(ClientManager *manager)
{
    if (manager == NULL) {
        return ERR_INVALID_ARG;
    }

    pthread_mutex_lock(&manager->mutex);
    if (manager->connection_count >= MAX_CLIENTS) {
        pthread_mutex_unlock(&manager->mutex);
        return ERR_CLIENT_FULL;
    }
    manager->connection_count++;
    pthread_mutex_unlock(&manager->mutex);
    return ERR_OK;
}

void client_manager_release_connection(ClientManager *manager)
{
    if (manager == NULL) {
        return;
    }

    pthread_mutex_lock(&manager->mutex);
    if (manager->connection_count > 0) {
        manager->connection_count--;
    }
    pthread_mutex_unlock(&manager->mutex);
}

int client_manager_login(ClientManager *manager, int client_fd,
                         const char *username,
                         char *session_id, size_t session_id_size)
{
    if (manager == NULL || client_fd < 0 || !is_valid_username(username)) {
        return ERR_INVALID_ARG;
    }

    char new_session[MAX_SESSION_ID_LEN];
    int rc = generate_session_id(new_session, sizeof(new_session));
    if (rc != ERR_OK) {
        return rc;
    }

    pthread_mutex_lock(&manager->mutex);

    /* 重复用户名检测 */
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (manager->clients[i].in_use &&
            strcmp(manager->clients[i].username, username) == 0) {
            pthread_mutex_unlock(&manager->mutex);
            return ERR_USER_EXISTS;
        }
    }

    /* 查找空闲槽位 */
    int slot = -1;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!manager->clients[i].in_use) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        pthread_mutex_unlock(&manager->mutex);
        return ERR_CLIENT_FULL;
    }

    Client *client = &manager->clients[slot];
    client->in_use = 1;
    client->client_fd = client_fd;
    snprintf(client->username, sizeof(client->username), "%s", username);
    snprintf(client->session_id, sizeof(client->session_id), "%s", new_session);
    int64_t now_ms = monotonic_now_ms();
    client->last_heartbeat_ms = (now_ms < 0) ? 0 : now_ms;
    client->suspect = 0;
    client->has_udp_addr = 0;
    memset(&client->udp_addr, 0, sizeof(client->udp_addr));
    manager->count++;

    pthread_mutex_unlock(&manager->mutex);

    if (session_id != NULL && session_id_size > 0) {
        snprintf(session_id, session_id_size, "%s", new_session);
    }
    return ERR_OK;
}

int client_manager_logout_by_fd(ClientManager *manager, int client_fd)
{
    if (manager == NULL) {
        return 0;
    }

    int removed = 0;
    pthread_mutex_lock(&manager->mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        Client *client = &manager->clients[i];
        if (client->in_use && client->client_fd == client_fd) {
            client->in_use = 0;
            client->client_fd = -1;
            client->username[0] = '\0';
            client->session_id[0] = '\0';
            client->last_heartbeat_ms = 0;
            client->suspect = 0;
            client->has_udp_addr = 0;
            memset(&client->udp_addr, 0, sizeof(client->udp_addr));
            if (manager->count > 0) {
                manager->count--;
            }
            removed = 1;
            break;
        }
    }
    pthread_mutex_unlock(&manager->mutex);
    return removed;
}

int client_manager_update_heartbeat(ClientManager *manager,
                                    const char *session_id,
                                    const struct sockaddr_in *udp_addr,
                                    int64_t now_ms)
{
    if (manager == NULL || session_id == NULL ||
        session_id[0] == '\0' || udp_addr == NULL) {
        return ERR_INVALID_ARG;
    }

    pthread_mutex_lock(&manager->mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        Client *client = &manager->clients[i];
        if (client->in_use &&
            strcmp(client->session_id, session_id) == 0) {
            client->last_heartbeat_ms = now_ms;
            client->udp_addr = *udp_addr;       /* 保存客户端 UDP 地址 */
            client->has_udp_addr = 1;
            client->suspect = 0;                /* 心跳恢复，清除疑似掉线标记 */
            pthread_mutex_unlock(&manager->mutex);
            return ERR_OK;
        }
    }
    pthread_mutex_unlock(&manager->mutex);
    return ERR_INVALID_SESSION;
}

int client_manager_check_heartbeats(ClientManager *manager, int64_t now_ms,
                                    HeartbeatEvent *events, int max_events)
{
    if (manager == NULL || events == NULL || max_events <= 0) {
        return 0;
    }

    const int64_t timeout_ms = (int64_t)HEARTBEAT_TIMEOUT_SEC * 1000;
    const int64_t offline_ms = timeout_ms +
                               (int64_t)HEARTBEAT_GRACE_SEC * 1000;
    int event_count = 0;

    pthread_mutex_lock(&manager->mutex);
    for (int i = 0; i < MAX_CLIENTS && event_count < max_events; i++) {
        Client *client = &manager->clients[i];
        if (!client->in_use) {
            continue;
        }

        int64_t age_ms = now_ms - client->last_heartbeat_ms;
        if (age_ms < 0) {
            age_ms = 0;
        }

        if (age_ms > offline_ms) {
            /* 超过 15 秒 + 10 秒宽限期，确认掉线：清理用户槽位并关闭 TCP 连接 */
            HeartbeatEvent *ev = &events[event_count++];
            memset(ev, 0, sizeof(*ev));
            snprintf(ev->username, sizeof(ev->username), "%s", client->username);
            snprintf(ev->session_id, sizeof(ev->session_id), "%s", client->session_id);
            ev->client_fd = client->client_fd;
            ev->is_offline = 1;

            /* 持有 manager 锁时 shutdown，避免 fd 被 TCP 线程关闭后复用造成竞态 */
            shutdown(client->client_fd, SHUT_RDWR);

            client->in_use = 0;
            client->client_fd = -1;
            client->username[0] = '\0';
            client->session_id[0] = '\0';
            client->last_heartbeat_ms = 0;
            client->suspect = 0;
            client->has_udp_addr = 0;
            memset(&client->udp_addr, 0, sizeof(client->udp_addr));
            if (manager->count > 0) {
                manager->count--;
            }
        } else if (age_ms > timeout_ms && !client->suspect) {
            /* 超过 15 秒未心跳，先标记为疑似掉线，进入宽限期 */
            client->suspect = 1;
            HeartbeatEvent *ev = &events[event_count++];
            memset(ev, 0, sizeof(*ev));
            snprintf(ev->username, sizeof(ev->username), "%s", client->username);
            snprintf(ev->session_id, sizeof(ev->session_id), "%s", client->session_id);
            ev->client_fd = client->client_fd;
            ev->is_offline = 0;
        }
    }
    pthread_mutex_unlock(&manager->mutex);
    return event_count;
}

int client_manager_get_user_count(ClientManager *manager)
{
    if (manager == NULL) {
        return 0;
    }
    pthread_mutex_lock(&manager->mutex);
    int count = manager->count;
    pthread_mutex_unlock(&manager->mutex);
    return count;
}

int client_manager_get_connection_count(ClientManager *manager)
{
    if (manager == NULL) {
        return 0;
    }
    pthread_mutex_lock(&manager->mutex);
    int count = manager->connection_count;
    pthread_mutex_unlock(&manager->mutex);
    return count;
}

int client_manager_send_to_user(ClientManager *manager,
                                const char *username, const char *line)
{
    if (manager == NULL || username == NULL || line == NULL) {
        return ERR_INVALID_ARG;
    }

    pthread_mutex_lock(&manager->mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        Client *client = &manager->clients[i];
        if (client->in_use && strcmp(client->username, username) == 0) {
            pthread_mutex_lock(&client->send_mutex);
            int rc = proto_send_line(client->client_fd, line);
            pthread_mutex_unlock(&client->send_mutex);
            pthread_mutex_unlock(&manager->mutex);
            return rc;
        }
    }
    pthread_mutex_unlock(&manager->mutex);
    return ERR_USER_NOT_FOUND;
}

int client_manager_send_to_fd(ClientManager *manager,
                              int client_fd, const char *line)
{
    if (manager == NULL || client_fd < 0 || line == NULL) {
        return ERR_INVALID_ARG;
    }

    pthread_mutex_lock(&manager->mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        Client *client = &manager->clients[i];
        if (client->in_use && client->client_fd == client_fd) {
            pthread_mutex_lock(&client->send_mutex);
            int rc = proto_send_line(client_fd, line);
            pthread_mutex_unlock(&client->send_mutex);
            pthread_mutex_unlock(&manager->mutex);
            return rc;
        }
    }
    /* 未登录连接没有共享槽位，不存在其他线程并发写入 */
    int rc = proto_send_line(client_fd, line);
    pthread_mutex_unlock(&manager->mutex);
    return rc;
}

int client_manager_broadcast(ClientManager *manager,
                             const char *line, int exclude_fd)
{
    if (manager == NULL || line == NULL) {
        return ERR_INVALID_ARG;
    }

    pthread_mutex_lock(&manager->mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        Client *client = &manager->clients[i];
        if (!client->in_use || client->client_fd == exclude_fd) {
            continue;
        }
        pthread_mutex_lock(&client->send_mutex);
        proto_send_line(client->client_fd, line);
        pthread_mutex_unlock(&client->send_mutex);
    }
    pthread_mutex_unlock(&manager->mutex);
    return ERR_OK;
}

int client_manager_broadcast_except_user(ClientManager *manager,
                                         const char *line,
                                         const char *exclude_username)
{
    if (manager == NULL || line == NULL) {
        return ERR_INVALID_ARG;
    }

    pthread_mutex_lock(&manager->mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        Client *client = &manager->clients[i];
        if (!client->in_use) {
            continue;
        }
        if (exclude_username != NULL &&
            strcmp(client->username, exclude_username) == 0) {
            continue;
        }
        pthread_mutex_lock(&client->send_mutex);
        proto_send_line(client->client_fd, line);
        pthread_mutex_unlock(&client->send_mutex);
    }
    pthread_mutex_unlock(&manager->mutex);
    return ERR_OK;
}

int client_manager_has_user(ClientManager *manager, const char *username)
{
    if (manager == NULL || username == NULL) {
        return 0;
    }

    pthread_mutex_lock(&manager->mutex);
    int found = 0;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (manager->clients[i].in_use &&
            strcmp(manager->clients[i].username, username) == 0) {
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&manager->mutex);
    return found;
}

int client_manager_build_userlist(ClientManager *manager,
                                  char *out, size_t out_size)
{
    if (manager == NULL || out == NULL || out_size == 0) {
        return ERR_INVALID_ARG;
    }

    pthread_mutex_lock(&manager->mutex);
    size_t used = 0;
    out[0] = '\0';
    for (int i = 0; i < MAX_CLIENTS; i++) {
        Client *client = &manager->clients[i];
        if (!client->in_use) {
            continue;
        }
        int n = snprintf(out + used, out_size - used, "%s%s",
                         used > 0 ? "," : "", client->username);
        if (n < 0 || (size_t)n >= out_size - used) {
            pthread_mutex_unlock(&manager->mutex);
            return ERR_INVALID_ARG;
        }
        used += (size_t)n;
    }
    pthread_mutex_unlock(&manager->mutex);
    return ERR_OK;
}
