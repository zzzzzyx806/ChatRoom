#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "chat_core.h"
#include "common.h"
#include "logger.h"

/*
 * 服务端入口（Phase 6 多进程架构 + Phase 9 生命周期日志）。
 * 用法：./chat_server [port]
 *
 * 主进程职责：
 *   - fork() 创建工作子进程，子进程执行 chat_core()
 *   - waitpid() 监控子进程，区分正常退出与异常退出
 *   - 子进程异常退出时按间隔等待并自动重启，超过重启次数上限后放弃
 *   - 捕获 SIGINT / SIGTERM，向子进程转发 SIGTERM，等待回收后正常退出
 *   - 将服务器启动/关闭、子进程异常退出与重启写入日志文件
 * 所有服务线程均在子进程 chat_core() 中创建，满足“先创建子进程，再创建线程”。
 */

static volatile sig_atomic_t g_stop_requested = 0;

static void handle_stop_signal(int signo)
{
    (void)signo;
    g_stop_requested = 1;
}

static int install_parent_signals(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_stop_signal;
    sigemptyset(&sa.sa_mask);
    /* 不设置 SA_RESTART，使阻塞的 waitpid 被信号中断，及时响应退出 */
    sa.sa_flags = 0;

    if (sigaction(SIGINT, &sa, NULL) < 0) {
        perror("sigaction SIGINT");
        return -1;
    }
    if (sigaction(SIGTERM, &sa, NULL) < 0) {
        perror("sigaction SIGTERM");
        return -1;
    }
    return 0;
}

/* 子进程恢复默认信号处理，使主进程转发的 SIGTERM 能终止子进程 */
static void reset_child_signals(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = SIG_DFL;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
}

/* 可被退出信号打断的重启等待；返回 1 表示等待完成，0 表示收到退出信号 */
static int wait_restart_interval(unsigned int seconds)
{
    struct timespec req;
    req.tv_sec = (time_t)seconds;
    req.tv_nsec = 0;

    while (nanosleep(&req, &req) < 0) {
        if (errno == EINTR) {
            if (g_stop_requested) {
                return 0;
            }
            continue;
        }
        return 0;
    }
    return g_stop_requested ? 0 : 1;
}

/* 等待子进程结束；若期间收到退出信号，则终止并回收子进程后返回 0 */
static int wait_child(pid_t child_pid, int *status)
{
    for (;;) {
        pid_t w = waitpid(child_pid, status, 0);
        if (w == child_pid) {
            return 1;
        }
        if (w < 0 && errno == EINTR) {
            if (g_stop_requested) {
                printf("[主进程] 收到退出信号，正在终止工作子进程 pid=%d\n",
                       (int)child_pid);
                if (kill(child_pid, SIGTERM) < 0 && errno != ESRCH) {
                    perror("kill child");
                }
                while (waitpid(child_pid, status, 0) < 0 && errno == EINTR) {
                }
                return 0;
            }
            continue;
        }
        if (w < 0) {
            perror("waitpid");
            return 0;
        }
    }
}

int main(int argc, char *argv[])
{
    /* 使输出在重定向到文件时也按行刷新，便于观察父子进程日志 */
    setvbuf(stdout, NULL, _IOLBF, 0);

    uint16_t port = TCP_PORT;

    if (argc > 2) {
        fprintf(stderr, "用法: %s [port]\n", argv[0]);
        return EXIT_FAILURE;
    }
    if (argc == 2) {
        char *end = NULL;
        long value = strtol(argv[1], &end, 10);
        if (end == argv[1] || *end != '\0' || value < 1 || value > 65535) {
            fprintf(stderr, "无效端口: %s\n", argv[1]);
            return EXIT_FAILURE;
        }
        port = (uint16_t)value;
    }

    if (install_parent_signals() != 0) {
        return EXIT_FAILURE;
    }

    printf("[主进程] 启动成功 pid=%d，最大重启次数=%d，重启间隔=%d 秒\n",
           (int)getpid(), CHILD_MAX_RESTARTS, CHILD_RESTART_INTERVAL_SEC);
    logger_append_system(LOG_FILE_PATH,
                         "服务器启动: 主进程 pid=%d, TCP 端口=%u, UDP 端口=%u",
                         (int)getpid(), (unsigned int)port, UDP_PORT);

    int restart_count = 0;

    for (;;) {
        if (g_stop_requested) {
            printf("[主进程] 收到退出信号，主进程退出\n");
            logger_append_system(LOG_FILE_PATH,
                                 "服务器关闭: 主进程 pid=%d 收到停止信号",
                                 (int)getpid());
            return EXIT_SUCCESS;
        }

        /* 先创建子进程，子进程内部再创建所有服务线程 */
        pid_t child_pid = fork();
        if (child_pid < 0) {
            perror("fork");
            logger_append_system(LOG_FILE_PATH,
                                 "服务器异常关闭: 主进程 pid=%d fork 失败",
                                 (int)getpid());
            return EXIT_FAILURE;
        }

        if (child_pid == 0) {
            /* 子进程：恢复默认信号处理并执行 chat_core() */
            reset_child_signals();
            int rc = chat_core(port);
            fflush(NULL);
            _exit(rc == ERR_OK ? EXIT_SUCCESS : EXIT_FAILURE);
        }

        printf("[主进程] 已创建工作子进程 pid=%d (重启次数 %d/%d)\n",
               (int)child_pid, restart_count, CHILD_MAX_RESTARTS);

        int status = 0;
        int reaped = wait_child(child_pid, &status);
        if (!reaped || g_stop_requested) {
            printf("[主进程] 工作子进程已回收，主进程正常退出\n");
            logger_append_system(LOG_FILE_PATH,
                                 "服务器关闭: 主进程 pid=%d 收到停止信号，"
                                 "已回收工作子进程 pid=%d",
                                 (int)getpid(), (int)child_pid);
            return EXIT_SUCCESS;
        }

        /* 正常退出判断：WIFEXITED 且退出码为 0，不再重启 */
        if (WIFEXITED(status)) {
            int exit_code = WEXITSTATUS(status);
            if (exit_code == EXIT_SUCCESS) {
                printf("[主进程] 工作子进程正常退出 (exit=0)，不再重启\n");
                logger_append_system(LOG_FILE_PATH,
                                     "服务器关闭: 主进程 pid=%d，"
                                     "工作子进程 pid=%d 正常退出",
                                     (int)getpid(), (int)child_pid);
                return EXIT_SUCCESS;
            }
            printf("[主进程] 工作子进程异常退出 (exit=%d)\n", exit_code);
            logger_append_system(LOG_FILE_PATH,
                                 "工作子进程异常退出: pid=%d, exit=%d",
                                 (int)child_pid, exit_code);
        } else if (WIFSIGNALED(status)) {
            /* 异常退出判断：被信号终止 */
            int sig = WTERMSIG(status);
            printf("[主进程] 工作子进程被信号终止 (signal=%d: %s)\n",
                   sig, strsignal(sig));
            logger_append_system(LOG_FILE_PATH,
                                 "工作子进程异常退出: pid=%d, signal=%d (%s)",
                                 (int)child_pid, sig, strsignal(sig));
        } else {
            printf("[主进程] 工作子进程异常结束 (status=0x%x)\n",
                   (unsigned int)status);
            logger_append_system(LOG_FILE_PATH,
                                 "工作子进程异常退出: pid=%d, status=0x%x",
                                 (int)child_pid, (unsigned int)status);
        }

        /* 重启次数限制 */
        if (restart_count >= CHILD_MAX_RESTARTS) {
            fprintf(stderr,
                    "[主进程] 已达到最大重启次数 %d，不再重启工作子进程\n",
                    CHILD_MAX_RESTARTS);
            logger_append_system(LOG_FILE_PATH,
                                 "服务器停止: 主进程 pid=%d 达到最大重启次数 %d，"
                                 "不再重启工作子进程",
                                 (int)getpid(), CHILD_MAX_RESTARTS);
            return EXIT_FAILURE;
        }

        restart_count++;
        printf("[主进程] %d 秒后第 %d/%d 次重启工作子进程...\n",
               CHILD_RESTART_INTERVAL_SEC, restart_count, CHILD_MAX_RESTARTS);
        logger_append_system(LOG_FILE_PATH,
                             "工作子进程自动重启: 第 %d/%d 次，等待 %d 秒",
                             restart_count, CHILD_MAX_RESTARTS,
                             CHILD_RESTART_INTERVAL_SEC);

        if (!wait_restart_interval(CHILD_RESTART_INTERVAL_SEC)) {
            printf("[主进程] 等待期间收到退出信号，主进程退出\n");
            logger_append_system(LOG_FILE_PATH,
                                 "服务器关闭: 主进程 pid=%d 在重启等待期间"
                                 "收到停止信号", (int)getpid());
            return EXIT_SUCCESS;
        }
    }
}
