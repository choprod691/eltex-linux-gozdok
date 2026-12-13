#ifndef IPV4_H
#define IPV4_H

#include <stddef.h>
#include <stdint.h>

// max - "255.255.255.255" (15 символов + 0)
#define IPV4_TEXT_SIZE 16

// преобразует ipv4-адрес в 32-битное число
int ipv4_parse(const char *text, uint32_t *address);

// проверяет что в маске сначала единицы, а затем нули
int ipv4_is_valid_mask(uint32_t mask);

// случайный 32-битный ipv4-адрес
uint32_t ipv4_generate(void);

// проверяет, принадлежат ли адрес и шлюз одной подсети
int ipv4_same_network(uint32_t gateway, uint32_t destination, uint32_t mask);

// 32-битный адрес в текст
void ipv4_to_string(uint32_t address, char output[], size_t size);

#endif
