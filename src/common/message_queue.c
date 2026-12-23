#include "message_queue.h"

#include <stdio.h>
#include <string.h>

void chat_message_init(ChatMessage *msg, ChatMessageType type,
                       const char *sender, const char *receiver,
                       const char *content)
{
    if (msg == NULL) {
        return;
    }
    memset(msg, 0, sizeof(*msg));
    msg->type = type;
    if (sender != NULL) {
        snprintf(msg->sender, sizeof(msg->sender), "%s", sender);
    }
    if (receiver != NULL) {
        snprintf(msg->receiver, sizeof(msg->receiver), "%s", receiver);
    }
    if (content != NULL) {
        snprintf(msg->content, sizeof(msg->content), "%s", content);
    }
    msg->timestamp = time(NULL);
}

int message_queue_init(MessageQueue *queue)
{
    if (queue == NULL) {
        return ERR_INVALID_ARG;
    }

    memset(queue, 0, sizeof(*queue));
    if (pthread_mutex_init(&queue->mutex, NULL) != 0) {
        return ERR_MUTEX;
    }
    if (pthread_cond_init(&queue->not_empty, NULL) != 0) {
        pthread_mutex_destroy(&queue->mutex);
        return ERR_MUTEX;
    }
    if (pthread_cond_init(&queue->not_full, NULL) != 0) {
        pthread_cond_destroy(&queue->not_empty);
        pthread_mutex_destroy(&queue->mutex);
        return ERR_MUTEX;
    }
    return ERR_OK;
}

int message_queue_push(MessageQueue *queue, const ChatMessage *msg)
{
    if (queue == NULL || msg == NULL) {
        return ERR_INVALID_ARG;
    }

    pthread_mutex_lock(&queue->mutex);

    /* 队列满：等待消费者取走元素或队列关闭 */
    while (queue->count == MSG_QUEUE_SIZE && !queue->shutdown) {
        pthread_cond_wait(&queue->not_full, &queue->mutex);
    }
    if (queue->shutdown) {
        pthread_mutex_unlock(&queue->mutex);
        return ERR_SHUTDOWN;
    }

    queue->items[queue->tail] = *msg;
    queue->tail = (queue->tail + 1) % MSG_QUEUE_SIZE;
    queue->count++;

    /* 唤醒等待的消费者 */
    pthread_cond_signal(&queue->not_empty);
    pthread_mutex_unlock(&queue->mutex);
    return ERR_OK;
}

int message_queue_pop(MessageQueue *queue, ChatMessage *msg)
{
    if (queue == NULL || msg == NULL) {
        return ERR_INVALID_ARG;
    }

    pthread_mutex_lock(&queue->mutex);

    /* 队列空：等待生产者放入元素或队列关闭 */
    while (queue->count == 0 && !queue->shutdown) {
        pthread_cond_wait(&queue->not_empty, &queue->mutex);
    }
    if (queue->count == 0 && queue->shutdown) {
        pthread_mutex_unlock(&queue->mutex);
        return ERR_SHUTDOWN;
    }

    *msg = queue->items[queue->head];
    queue->head = (queue->head + 1) % MSG_QUEUE_SIZE;
    queue->count--;

    /* 唤醒等待的生产者 */
    pthread_cond_signal(&queue->not_full);
    pthread_mutex_unlock(&queue->mutex);
    return ERR_OK;
}

void message_queue_shutdown(MessageQueue *queue)
{
    if (queue == NULL) {
        return;
    }

    pthread_mutex_lock(&queue->mutex);
    queue->shutdown = 1;
    /* 广播唤醒所有等待在空队列/满队列上的线程 */
    pthread_cond_broadcast(&queue->not_empty);
    pthread_cond_broadcast(&queue->not_full);
    pthread_mutex_unlock(&queue->mutex);
}

void message_queue_destroy(MessageQueue *queue)
{
    if (queue == NULL) {
        return;
    }
    pthread_cond_destroy(&queue->not_empty);
    pthread_cond_destroy(&queue->not_full);
    pthread_mutex_destroy(&queue->mutex);
    memset(queue, 0, sizeof(*queue));
}

int message_queue_size(MessageQueue *queue)
{
    if (queue == NULL) {
        return 0;
    }
    pthread_mutex_lock(&queue->mutex);
    int count = queue->count;
    pthread_mutex_unlock(&queue->mutex);
    return count;
}
