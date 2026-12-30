#include "client_connection_state.h"

#include <string.h>

#include "common.h"

int client_connection_state_init(ClientConnectionState *state)
{
    if (state == NULL) {
        return ERR_INVALID_ARG;
    }
    memset(state, 0, sizeof(*state));
    if (pthread_mutex_init(&state->mutex, NULL) != 0) {
        return ERR_MUTEX;
    }
    if (pthread_cond_init(&state->cond, NULL) != 0) {
        pthread_mutex_destroy(&state->mutex);
        return ERR_MUTEX;
    }
    state->connected = 1;
    state->local_quit = 0;
    return ERR_OK;
}

void client_connection_state_destroy(ClientConnectionState *state)
{
    if (state == NULL) {
        return;
    }
    pthread_cond_destroy(&state->cond);
    pthread_mutex_destroy(&state->mutex);
    memset(state, 0, sizeof(*state));
}

int client_connection_state_is_connected(ClientConnectionState *state)
{
    if (state == NULL) {
        return 0;
    }
    pthread_mutex_lock(&state->mutex);
    int connected = state->connected;
    pthread_mutex_unlock(&state->mutex);
    return connected;
}

int client_connection_state_is_local_quit(ClientConnectionState *state)
{
    if (state == NULL) {
        return 0;
    }
    pthread_mutex_lock(&state->mutex);
    int local_quit = state->local_quit;
    pthread_mutex_unlock(&state->mutex);
    return local_quit;
}

void client_connection_state_mark_quit(ClientConnectionState *state)
{
    if (state == NULL) {
        return;
    }
    pthread_mutex_lock(&state->mutex);
    state->local_quit = 1;
    pthread_mutex_unlock(&state->mutex);
}

void client_connection_state_mark_disconnected(ClientConnectionState *state,
                                               int *was_local_quit)
{
    if (state == NULL) {
        return;
    }
    pthread_mutex_lock(&state->mutex);
    if (was_local_quit != NULL) {
        *was_local_quit = state->local_quit;
    }
    state->connected = 0;
    pthread_cond_broadcast(&state->cond);
    pthread_mutex_unlock(&state->mutex);
}
