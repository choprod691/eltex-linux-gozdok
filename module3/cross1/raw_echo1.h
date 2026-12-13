#ifndef RAW_ECHO1_H
#define RAW_ECHO1_H

#include <netinet/in.h>
#include <stddef.h>
#include <stdint.h>

#define ECHO_SERVER_PORT 7779
#define ECHO_MAX_TEXT 1000
#define ECHO_MAX_PAYLOAD (ECHO_MAX_TEXT + 32)
#define ECHO_HEADER_SIZE 8
#define ECHO_MAX_DATAGRAM (ECHO_HEADER_SIZE + ECHO_MAX_PAYLOAD)
#define RAW_UDP_BUFFER_SIZE 2048

typedef enum {
    ECHO_TEXT = 1,
    ECHO_REPLY = 2,
    ECHO_CLOSE = 3
} echo_type;

typedef struct {
    echo_type type;
    const uint8_t *payload;
    size_t payload_size;
} echo_message;

typedef struct {
    struct in_addr src_ip;
    struct in_addr dst_ip;
    uint16_t src_port;
    uint16_t dst_port;
    const uint8_t *payload;
    size_t payload_size;
} udp_packet;

size_t echo_build(uint8_t *buffer, size_t capacity, echo_type type,
                  const void *payload, size_t payload_size);
int echo_parse(const uint8_t *data, size_t size, echo_message *message);

int raw_udp_open(void);
int raw_udp_receive(int fd, uint8_t *buffer, size_t capacity,
                    udp_packet *packet);
int raw_udp_send(int fd, struct in_addr src_ip, uint16_t src_port,
                 struct in_addr dst_ip, uint16_t dst_port,
                 const void *payload, size_t payload_size);

#endif