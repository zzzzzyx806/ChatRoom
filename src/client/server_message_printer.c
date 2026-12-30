#include "server_message_printer.h"

#include <string.h>

#include "protocol.h"
#include "terminal_output.h"

void server_message_print(const char *line)
{
    if (line == NULL) {
        return;
    }

    if (strncmp(line, PROTO_RESP_MSG "|",
                sizeof(PROTO_RESP_MSG "|") - 1) == 0) {
        const char *rest = line + sizeof(PROTO_RESP_MSG "|") - 1;
        const char *sep = strchr(rest, PROTO_FIELD_SEP);
        if (sep != NULL) {
            terminal_output_print("[群聊] %.*s: %s",
                                  (int)(sep - rest), rest, sep + 1);
        } else {
            terminal_output_print("[群聊] %s", rest);
        }
    } else if (strncmp(line, PROTO_RESP_PRIVATE "|",
                       sizeof(PROTO_RESP_PRIVATE "|") - 1) == 0) {
        const char *rest = line + sizeof(PROTO_RESP_PRIVATE "|") - 1;
        const char *sep = strchr(rest, PROTO_FIELD_SEP);
        if (sep != NULL) {
            terminal_output_print("[私聊] %.*s: %s",
                                  (int)(sep - rest), rest, sep + 1);
        } else {
            terminal_output_print("[私聊] %s", rest);
        }
    } else if (strncmp(line, PROTO_RESP_NOTICE "|",
                       sizeof(PROTO_RESP_NOTICE "|") - 1) == 0) {
        terminal_output_print("[通知] %s",
                              line + sizeof(PROTO_RESP_NOTICE "|") - 1);
    } else if (strncmp(line, PROTO_RESP_USERLIST "|",
                       sizeof(PROTO_RESP_USERLIST "|") - 1) == 0) {
        terminal_output_print("[在线用户] %s",
                              line + sizeof(PROTO_RESP_USERLIST "|") - 1);
    } else if (strncmp(line, PROTO_RESP_ERROR "|",
                       sizeof(PROTO_RESP_ERROR "|") - 1) == 0) {
        terminal_output_print("[错误] %s",
                              line + sizeof(PROTO_RESP_ERROR "|") - 1);
    } else {
        terminal_output_print("[服务器] %s", line);
    }
}
