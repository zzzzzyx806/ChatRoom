#include "client_messaging.h"

#include <string.h>

#include "protocol.h"

int client_messaging_send_to_user(ClientManager *manager,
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

int client_messaging_send_to_fd(ClientManager *manager,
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

int client_messaging_broadcast(ClientManager *manager,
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

int client_messaging_broadcast_except_user(ClientManager *manager,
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
