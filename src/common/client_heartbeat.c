#include "client_heartbeat.h"

#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

int client_heartbeat_update(ClientManager *manager,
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

int client_heartbeat_check(ClientManager *manager, int64_t now_ms,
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
