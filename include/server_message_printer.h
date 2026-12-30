#ifndef CHATROOM_SERVER_MESSAGE_PRINTER_H
#define CHATROOM_SERVER_MESSAGE_PRINTER_H

/*
 * 服务端消息显示模块。
 * 将服务器推送的协议行格式化为群聊、私聊、通知、在线用户、错误等终端输出。
 */
void server_message_print(const char *line);

#endif /* CHATROOM_SERVER_MESSAGE_PRINTER_H */
