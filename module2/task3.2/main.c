#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "ipv4.h"

static void print_usage(const char *program_name) {
    fprintf(stderr,
            "Использование: %s <IP шлюза> <маска подсети> <количество пакетов>\n",
            program_name);
    fprintf(stderr, "Пример: %s 192.168.1.1 255.255.255.0 10\n",
            program_name);
}

// разбирает число
static int parse_packet_count(const char *text, int *count) {
    char *end;
    long value;

    errno = 0;
    value = strtol(text, &end, 10);

    if (errno != 0 || text[0] == '\0' || *end != '\0' ||
        value <= 0 || value > INT_MAX) {
        return -1;
    }

    *count = (int)value;
    return 0;
}

int main(int argc, char *argv[]) {
    uint32_t gateway;
    uint32_t mask;
    int packet_count;
    int local_count = 0;
    int remote_count = 0;

    if (argc != 4) {
        print_usage(argv[0]);
        return 1;
    }

    if (ipv4_parse(argv[1], &gateway) != 0) {
        fprintf(stderr, "Ошибка: неверный IPv4-адрес шлюза.\n");
        return 1;
    }

    if (ipv4_parse(argv[2], &mask) != 0) {
        fprintf(stderr, "Ошибка: неверная маска подсети.\n");
        return 1;
    }

    if (!ipv4_is_valid_mask(mask)) {
        fprintf(stderr,
                "Ошибка: в маске единицы должны идти слева без разрывов.\n");
        return 1;
    }

    if (parse_packet_count(argv[3], &packet_count) != 0) {
        fprintf(stderr, "Ошибка: количество пакетов должно быть положительным целым числом.\n");
        return 1;
    }

    srand((unsigned int)time(NULL));

    char gateway_text[IPV4_TEXT_SIZE];
    char mask_text[IPV4_TEXT_SIZE];
    char network_text[IPV4_TEXT_SIZE];

    ipv4_to_string(gateway, gateway_text, sizeof(gateway_text));
    ipv4_to_string(mask, mask_text, sizeof(mask_text));
    ipv4_to_string(gateway & mask, network_text, sizeof(network_text));

    printf("Шлюз: %s\n", gateway_text);
    printf("Маска: %s\n", mask_text);
    printf("Адрес подсети: %s\n", network_text);
    printf("Количество пакетов: %d\n\n", packet_count);

    for (int i = 0; i < packet_count; i++) {
        uint32_t destination = ipv4_generate();
        char destination_text[IPV4_TEXT_SIZE];

        ipv4_to_string(destination, destination_text, sizeof(destination_text));

        if (ipv4_same_network(gateway, destination, mask)) {
            local_count++;
            printf("Пакет %4d: %-15s — своя подсеть, прямая отправка\n",
                   i + 1, destination_text);
        } else {
            remote_count++;
            printf("Пакет %4d: %-15s — другая сеть, отправка через шлюз\n",
                   i + 1, destination_text);
        }
    }

    printf("\nСтатистика:\n");
    printf("Своя подсеть: %d шт. (%.2f%%)\n",
           local_count, (double)local_count * 100.0 / packet_count);
    printf("Другие сети:  %d шт. (%.2f%%)\n",
           remote_count, (double)remote_count * 100.0 / packet_count);

    return 0;
}
