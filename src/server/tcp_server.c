#include "tcp_server.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "broadcast_worker.h"
#include "client_registry.h"
#include "common.h"
#include "logger.h"
#include "message_queue.h"
#include "server_context.h"
#include "tcp_listener.h"
#include "udp_server.h"

int tcp_server_run(uint16_t port)
{
    ClientManager manager;
    MessageQueue chat_queue;
    MessageQueue log_queue;
    Logger logger;

    int rc = client_registry_init(&manager);
    if (rc != ERR_OK) {
        fprintf(stderr, "用户管理器初始化失败: %d\n", rc);
        return rc;
    }
    rc = message_queue_init(&chat_queue);
    if (rc != ERR_OK) {
        fprintf(stderr, "广播队列初始化失败: %d\n", rc);
        client_registry_destroy(&manager);
        return rc;
    }
    rc = message_queue_init(&log_queue);
    if (rc != ERR_OK) {
        fprintf(stderr, "日志队列初始化失败: %d\n", rc);
        message_queue_destroy(&chat_queue);
        client_registry_destroy(&manager);
        return rc;
    }
    rc = logger_start(&logger, &log_queue, LOG_FILE_PATH);
    if (rc != ERR_OK) {
        fprintf(stderr, "日志线程启动失败: %d\n", rc);
        message_queue_destroy(&log_queue);
        message_queue_destroy(&chat_queue);
        client_registry_destroy(&manager);
        return rc;
    }

    int listen_fd = tcp_listener_socket_create(port);
    if (listen_fd < 0) {
        logger_stop(&logger);
        message_queue_destroy(&log_queue);
        message_queue_destroy(&chat_queue);
        client_registry_destroy(&manager);
        return listen_fd;
    }

    ServerContext server_ctx;
    server_ctx.manager = &manager;
    server_ctx.chat_queue = &chat_queue;
    server_ctx.log_queue = &log_queue;

    pthread_t broadcast_tid;
    int pthread_rc = pthread_create(&broadcast_tid, NULL,
                                    broadcast_thread, &server_ctx);
    if (pthread_rc != 0) {
        fprintf(stderr, "pthread_create 失败: %s\n", strerror(pthread_rc));
        close(listen_fd);
        logger_stop(&logger);
        message_queue_destroy(&log_queue);
        message_queue_destroy(&chat_queue);
        client_registry_destroy(&manager);
        return ERR_THREAD;
    }

    printf("[TCP] 服务器监听端口 %u，最大连接数 %d\n",
           (unsigned int)port, MAX_CLIENTS);
    printf("[LOG] 日志线程已启动，日志文件: %s\n", LOG_FILE_PATH);

    /* 启动服务端 UDP 模块：UDP Socket + 心跳接收线程 + 心跳检测线程 */
    UdpServer udp;
    int udp_rc = udp_server_start(&udp, &server_ctx, UDP_PORT);
    if (udp_rc != ERR_OK) {
        fprintf(stderr, "UDP 服务启动失败: %d\n", udp_rc);
        message_queue_shutdown(&chat_queue);
        message_queue_shutdown(&log_queue);
        pthread_join(broadcast_tid, NULL);
        logger_stop(&logger);
        close(listen_fd);
        message_queue_destroy(&log_queue);
        message_queue_destroy(&chat_queue);
        client_registry_destroy(&manager);
        return udp_rc;
    }

    TcpListener listener_ctx;
    listener_ctx.listen_fd = listen_fd;
    listener_ctx.server = &server_ctx;
    listener_ctx.result = ERR_OK;

    pthread_t accept_tid;
    pthread_rc = pthread_create(&accept_tid, NULL,
                                tcp_listener_accept_loop, &listener_ctx);
    if (pthread_rc != 0) {
        fprintf(stderr, "pthread_create 失败: %s\n", strerror(pthread_rc));
        udp_server_stop(&udp);
        message_queue_shutdown(&chat_queue);
        message_queue_shutdown(&log_queue);
        pthread_join(broadcast_tid, NULL);
        logger_stop(&logger);
        close(listen_fd);
        message_queue_destroy(&log_queue);
        message_queue_destroy(&chat_queue);
        client_registry_destroy(&manager);
        return ERR_THREAD;
    }

    pthread_join(accept_tid, NULL);
    int result = listener_ctx.result;

    /* 先停止 UDP 线程，再唤醒并回收广播线程与日志线程，最后销毁同步对象 */
    udp_server_stop(&udp);
    message_queue_shutdown(&chat_queue);
    message_queue_shutdown(&log_queue);
    pthread_join(broadcast_tid, NULL);
    logger_stop(&logger);

    close(listen_fd);
    message_queue_destroy(&log_queue);
    message_queue_destroy(&chat_queue);
    client_registry_destroy(&manager);
    return result;
}
