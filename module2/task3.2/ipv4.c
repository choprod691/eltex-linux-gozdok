#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>

#include "ipv4.h"

int ipv4_parse(const char *text, uint32_t *address) {
    struct in_addr binary_address;

    if (inet_pton(AF_INET, text, &binary_address) != 1) {
        return -1;
    }

    // переводим адрес из сетевого порядка
    *address = ntohl(binary_address.s_addr);
    return 0;
}

int ipv4_is_valid_mask(uint32_t mask) {
    int zero_found = 0;

    // просматриваем маску
    for (int bit = 31; bit >= 0; bit--) {
        if ((mask & (1u << bit)) != 0) {
            if (zero_found) {
                // единица после нуля - разрыв маски
                return 0;
            }
        } else {
            zero_found = 1;
        }
    }

    return 1;
}

uint32_t ipv4_generate(void) {
    uint32_t address = 0;

    // адрес из четырёх октетов
    for (int i = 0; i < 4; i++) {
        address = (address << 8) | (uint32_t)(rand() & 0xff);
    }

    return address;
}

int ipv4_same_network(uint32_t gateway, uint32_t destination, uint32_t mask) {
    return (gateway & mask) == (destination & mask);
}

void ipv4_to_string(uint32_t address, char output[], size_t size) {
    unsigned int first = (address >> 24) & 0xffu;
    unsigned int second = (address >> 16) & 0xffu;
    unsigned int third = (address >> 8) & 0xffu;
    unsigned int fourth = address & 0xffu;

    snprintf(output, size, "%u.%u.%u.%u",
             first, second, third, fourth);
}
