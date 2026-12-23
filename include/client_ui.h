#ifndef CHATROOM_CLIENT_UI_H
#define CHATROOM_CLIENT_UI_H

/*
 * 客户端终端输出模块（Phase 8）。
 * 主线程、TCP 接收线程、UDP 心跳线程的所有终端输出都通过本模块互斥写入，
 * 保证一整行内容不会被其他线程的输出打断，并在交互式终端下维护输入提示符。
 */

/* 初始化终端输出状态（检测标准输入是否为交互式终端） */
void client_ui_init(void);

/* 线程安全地输出一整行（自动追加换行） */
void client_ui_print(const char *fmt, ...);

/* 交互式终端下显示主线程输入提示符 "> "（已显示时不重复输出） */
void client_ui_prompt(void);

/* 主线程读取到一行输入后清除提示符状态 */
void client_ui_input_started(void);

#endif /* CHATROOM_CLIENT_UI_H */
