#include "terminal_output.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <unistd.h>

/* 保护整个客户端进程对 stdout 的行级输出 */
static pthread_mutex_t g_output_mutex = PTHREAD_MUTEX_INITIALIZER;
static int g_interactive = 0;   /* 标准输入为终端时才显示提示符 */
static int g_prompt_shown = 0;

void terminal_output_init(void)
{
    pthread_mutex_lock(&g_output_mutex);
    g_interactive = isatty(STDIN_FILENO) ? 1 : 0;
    g_prompt_shown = 0;
    pthread_mutex_unlock(&g_output_mutex);
}

void terminal_output_print(const char *fmt, ...)
{
    char buf[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    pthread_mutex_lock(&g_output_mutex);
    if (g_prompt_shown) {
        /* 异步消息到来时先换行，输出消息后再恢复提示符 */
        fputc('\n', stdout);
    }
    fputs(buf, stdout);
    fputc('\n', stdout);
    if (g_prompt_shown) {
        fputs("> ", stdout);
    }
    fflush(stdout);
    pthread_mutex_unlock(&g_output_mutex);
}

void terminal_output_prompt(void)
{
    pthread_mutex_lock(&g_output_mutex);
    if (g_interactive && !g_prompt_shown) {
        fputs("> ", stdout);
        fflush(stdout);
        g_prompt_shown = 1;
    }
    pthread_mutex_unlock(&g_output_mutex);
}

void terminal_output_input_started(void)
{
    pthread_mutex_lock(&g_output_mutex);
    g_prompt_shown = 0;
    pthread_mutex_unlock(&g_output_mutex);
}
