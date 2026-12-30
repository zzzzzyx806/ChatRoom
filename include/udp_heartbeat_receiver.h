#ifndef CHATROOM_UDP_HEARTBEAT_RECEIVER_H
#define CHATROOM_UDP_HEARTBEAT_RECEIVER_H

/*
 * UDP 心跳接收线程模块。
 * recvfrom() 接收 HEARTBEAT|<session_id>，验证 session_id 后更新用户心跳并回复 HEARTBEAT_OK。
 * 线程参数为 UdpServer*。
 */
void *udp_heartbeat_receiver_thread(void *arg);

#endif /* CHATROOM_UDP_HEARTBEAT_RECEIVER_H */
