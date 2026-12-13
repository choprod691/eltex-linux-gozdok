#ifndef PROTOCOL7_H
#define PROTOCOL7_H

#include <stdint.h>

#define PORT7 7778
#define MAX_PAYLOAD (16 * 1024 * 1024)   // защита от мусорного size

enum { MSG_JOIN = 1, MSG_TEXT = 2, MSG_FILE = 3, MSG_LEAVE = 4 };

struct msg_header {
    uint32_t type;   // MSG_*
    uint32_t size;   // длина payload в байтах
};

#endif