#ifndef CHATROOM_HEARTBEAT_MONITOR_H
#define CHATROOM_HEARTBEAT_MONITOR_H

/*
 * 服务端心跳检测线程模块。
 * 周期检查在线用户心跳时间：疑似掉线记录系统日志，确认离线发布异常掉线事件。
 * 线程参数为 UdpServer*。
 */
void *heartbeat_monitor_thread(void *arg);

#endif /* CHATROOM_HEARTBEAT_MONITOR_H */
