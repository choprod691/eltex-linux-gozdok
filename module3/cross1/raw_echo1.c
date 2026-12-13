#include "raw_echo1.h"

#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define IPV4_HEADER_SIZE 20
#define UDP_HEADER_SIZE 8
#define RAW_MAX_IP_PACKET 1500

static const uint8_t protocol_magic[4] = {'R', 'E', 'C', 'H'};
static const uint8_t protocol_version = 1;

static uint16_t read_u16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static void write_u16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)(value & 0xff);
}

size_t echo_build(uint8_t *buffer, size_t capacity, echo_type type,
                  const void *payload, size_t payload_size)
{
    if (type != ECHO_TEXT && type != ECHO_REPLY && type != ECHO_CLOSE)
        return 0;
    if (payload_size > ECHO_MAX_PAYLOAD)
        return 0;
    if (payload_size > 0 && payload == NULL)
        return 0;
    if (capacity < ECHO_HEADER_SIZE + payload_size)
        return 0;

    memcpy(buffer, protocol_magic, sizeof(protocol_magic));
    buffer[4] = protocol_version;
    buffer[5] = (uint8_t)type;
    write_u16(buffer + 6, (uint16_t)payload_size);

    if (payload_size > 0)
        memcpy(buffer + ECHO_HEADER_SIZE, payload, payload_size);

    return ECHO_HEADER_SIZE + payload_size;
}

int echo_parse(const uint8_t *data, size_t size, echo_message *message)
{
    if (data == NULL || message == NULL || size < ECHO_HEADER_SIZE)
        return -1;
    if (memcmp(data, protocol_magic, sizeof(protocol_magic)) != 0)
        return -1;
    if (data[4] != protocol_version)
        return -1;
    if (data[5] != ECHO_TEXT && data[5] != ECHO_REPLY &&
        data[5] != ECHO_CLOSE)
        return -1;

    size_t payload_size = read_u16(data + 6);
    if (size != ECHO_HEADER_SIZE + payload_size)
        return -1;

    message->type = (echo_type)data[5];
    message->payload = data + ECHO_HEADER_SIZE;
    message->payload_size = payload_size;
    return 0;
}

// суммируем 16-битные слова в сетевом порядке байт
static uint32_t add_words(uint32_t sum, const uint8_t *data, size_t size)
{
    while (size >= 2) {
        sum += read_u16(data);
        data += 2;
        size -= 2;
    }

    // если длина нечётная, последний байт дополняется справа нулём
    if (size == 1)
        sum += (uint32_t)data[0] << 8;

    return sum;
}

static uint16_t finish_checksum(uint32_t sum)
{
    while ((sum >> 16) != 0)
        sum = (sum & 0xffffu) + (sum >> 16);

    return (uint16_t)(~sum & 0xffffu);
}

static uint16_t buffer_checksum(const uint8_t *data, size_t size)
{
    return finish_checksum(add_words(0, data, size));
}

static uint16_t udp_checksum(const uint8_t *udp, size_t udp_size,
                             const struct in_addr *src_ip,
                             const struct in_addr *dst_ip)
{
    uint32_t sum = 0;
    uint8_t pseudo_trailer[4];

    // псевдозаголовок: IP отправителя, IP получателя, 0, протокол, длина
    sum = add_words(sum, (const uint8_t *)&src_ip->s_addr, 4);
    sum = add_words(sum, (const uint8_t *)&dst_ip->s_addr, 4);
    pseudo_trailer[0] = 0;
    pseudo_trailer[1] = IPPROTO_UDP;
    write_u16(pseudo_trailer + 2, (uint16_t)udp_size);
    sum = add_words(sum, pseudo_trailer, sizeof(pseudo_trailer));
    sum = add_words(sum, udp, udp_size);

    uint16_t result = finish_checksum(sum);

    // нулевая контрольная сумма UDP - сумма отключена; результат = нулю - передаём 0xffff
    return (result == 0) ? 0xffff : result;
}

int raw_udp_open(void)
{
    int fd = socket(AF_INET, SOCK_RAW, IPPROTO_UDP);
    if (fd == -1)
        return -1;

    // при отправке передаём ядру IPv4-заголовок
    int enabled = 1;
    if (setsockopt(fd, IPPROTO_IP, IP_HDRINCL,
                   &enabled, sizeof(enabled)) == -1) {
        int saved_errno = errno;
        close(fd);
        errno = saved_errno;
        return -1;
    }

    return fd;
}

int raw_udp_receive(int fd, uint8_t *buffer, size_t capacity,
                    udp_packet *packet)
{
    ssize_t received = recvfrom(fd, buffer, capacity, 0, NULL, NULL);
    if (received == -1)
        return -1;

    if ((size_t)received < IPV4_HEADER_SIZE + UDP_HEADER_SIZE)
        return 0;

    const uint8_t *ip = buffer;

    if ((ip[0] >> 4) != 4)
        return 0;

    size_t ip_header_size = (size_t)(ip[0] & 0x0f) * 4;
    if (ip_header_size < IPV4_HEADER_SIZE ||
        (size_t)received < ip_header_size + UDP_HEADER_SIZE)
        return 0;

    size_t ip_total_size = read_u16(ip + 2);
    if (ip_total_size < ip_header_size + UDP_HEADER_SIZE ||
        ip_total_size > (size_t)received)
        return 0;

    if (ip[9] != IPPROTO_UDP)
        return 0;

    // наши сообщения не фрагментируются, чужие фрагменты пропускаются
    uint16_t fragment_field = read_u16(ip + 6);
    if ((fragment_field & 0x3fffu) != 0)
        return 0;

    const uint8_t *udp = ip + ip_header_size;
    size_t udp_size = read_u16(udp + 4);
    if (udp_size < UDP_HEADER_SIZE ||
        ip_header_size + udp_size > ip_total_size)
        return 0;

    memcpy(&packet->src_ip, ip + 12, sizeof(packet->src_ip));
    memcpy(&packet->dst_ip, ip + 16, sizeof(packet->dst_ip));
    packet->src_port = read_u16(udp);
    packet->dst_port = read_u16(udp + 2);
    packet->payload = udp + UDP_HEADER_SIZE;
    packet->payload_size = udp_size - UDP_HEADER_SIZE;

    return 1;
}

int raw_udp_send(int fd, struct in_addr src_ip, uint16_t src_port,
                 struct in_addr dst_ip, uint16_t dst_port,
                 const void *payload, size_t payload_size)
{
    if (payload_size > 0 && payload == NULL) {
        errno = EINVAL;
        return -1;
    }

    size_t udp_size = UDP_HEADER_SIZE + payload_size;
    size_t ip_size = IPV4_HEADER_SIZE + udp_size;

    if (ip_size > RAW_MAX_IP_PACKET || udp_size > 0xffffu) {
        errno = EMSGSIZE;
        return -1;
    }

    uint8_t packet[RAW_MAX_IP_PACKET];
    memset(packet, 0, IPV4_HEADER_SIZE + UDP_HEADER_SIZE);

    uint8_t *ip = packet;
    ip[0] = 0x45;                 // ipv4, длина заголовка 20 байт
    ip[1] = 0;                    // dscp/ecn не используются
    write_u16(ip + 2, (uint16_t)ip_size);

    static uint16_t next_ip_id = 0;
    write_u16(ip + 4, next_ip_id++);
    write_u16(ip + 6, 0);         // фрагментация не нужна
    ip[8] = 64;                   // ttl
    ip[9] = IPPROTO_UDP;

    memcpy(ip + 12, &src_ip.s_addr, 4);
    memcpy(ip + 16, &dst_ip.s_addr, 4);

    write_u16(ip + 10, buffer_checksum(ip, IPV4_HEADER_SIZE));

    uint8_t *udp = ip + IPV4_HEADER_SIZE;
    write_u16(udp, src_port);
    write_u16(udp + 2, dst_port);
    write_u16(udp + 4, (uint16_t)udp_size);

    if (payload_size > 0)
        memcpy(udp + UDP_HEADER_SIZE, payload, payload_size);

    write_u16(udp + 6,
              udp_checksum(udp, udp_size, &src_ip, &dst_ip));

    struct sockaddr_in destination;
    memset(&destination, 0, sizeof(destination));
    destination.sin_family = AF_INET;

    // для raw-сокета порт уже записан в udp-заголовке, в sockaddr_in он игнорируется
    destination.sin_port = 0;
    destination.sin_addr = dst_ip;

    ssize_t sent = sendto(fd, packet, ip_size, 0,
                          (struct sockaddr *)&destination,
                          sizeof(destination));
    if (sent == -1)
        return -1;

    if ((size_t)sent != ip_size) {
        errno = EIO;
        return -1;
    }

    return 0;
}