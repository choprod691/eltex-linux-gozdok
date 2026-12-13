#include "raw_echo1.h"

#include <arpa/inet.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CLIENT_BUCKETS 64

typedef struct {
    uint32_t ip;       // ipv4 в сетевом порядке байт
    uint16_t port;     // порт в host byte order
} client_key;

typedef struct client_node {
    client_key key;
    unsigned long counter;
    struct client_node *next;
} client_node;

static client_node *clients[CLIENT_BUCKETS];
static volatile sig_atomic_t stop_requested = 0;

static void on_signal(int sig)
{
    (void)sig;
    stop_requested = 1;
}

static void setup_signals(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    if (sigaction(SIGINT, &sa, NULL) == -1 ||
        sigaction(SIGTERM, &sa, NULL) == -1) {
        perror("sigaction");
        exit(EXIT_FAILURE);
    }
}

static unsigned bucket_index(client_key key)
{
    // умножение и xor перемешивают биты адреса и порта
    uint32_t hash = key.ip ^ ((uint32_t)key.port * 2654435761u);
    hash ^= hash >> 16;

    return (unsigned)(hash % CLIENT_BUCKETS);
}

static int same_key(client_key left, client_key right)
{
    return left.ip == right.ip && left.port == right.port;
}

static client_node *get_or_add_client(client_key key)
{
    unsigned index = bucket_index(key);
    client_node *node = clients[index];

    while (node != NULL) {
        if (same_key(node->key, key))
            return node;
        node = node->next;
    }

    node = calloc(1, sizeof(*node));
    if (node == NULL)
        return NULL;

    node->key = key;
    node->counter = 0;
    node->next = clients[index];
    clients[index] = node;

    char ip_text[INET_ADDRSTRLEN];
    struct in_addr address = {.s_addr = key.ip};
    inet_ntop(AF_INET, &address, ip_text, sizeof(ip_text));
    printf("NEW %s:%u\n", ip_text, key.port);

    return node;
}

static int remove_client(client_key key)
{
    unsigned index = bucket_index(key);

    // указатель на указатель позволяет удалить и первый узел цепочки
    client_node **link = &clients[index];

    while (*link != NULL) {
        client_node *node = *link;

        if (same_key(node->key, key)) {
            *link = node->next;
            free(node);
            return 1;
        }

        link = &node->next;
    }

    return 0;
}

static void free_all_clients(void)
{
    for (size_t i = 0; i < CLIENT_BUCKETS; i++) {
        client_node *node = clients[i];

        while (node != NULL) {
            client_node *next = node->next;
            free(node);
            node = next;
        }

        clients[i] = NULL;
    }
}

static client_key make_key(const udp_packet *packet)
{
    client_key key = {
        .ip = packet->src_ip.s_addr,
        .port = packet->src_port
    };

    return key;
}

static void print_close_message(client_key key, int removed)
{
    char ip_text[INET_ADDRSTRLEN];
    struct in_addr address = {.s_addr = key.ip};
    inet_ntop(AF_INET, &address, ip_text, sizeof(ip_text));

    if (removed)
        printf("CLOSE %s:%u — счётчик удалён\n", ip_text, key.port);
    else
        printf("CLOSE %s:%u — клиент уже отсутствовал\n",
               ip_text, key.port);
}

int main(void)
{
    setup_signals();

    int raw_fd = raw_udp_open();
    if (raw_fd == -1) {
        if (errno == EPERM)
            fprintf(stderr, "Нужны права root: запустите через sudo\n");
        else
            perror("raw_udp_open");

        return EXIT_FAILURE;
    }

    printf("RAW echo-сервер слушает UDP-порт %d. Ctrl+C для выхода.\n",
           ECHO_SERVER_PORT);

    uint8_t receive_buffer[RAW_UDP_BUFFER_SIZE];
    int exit_status = EXIT_SUCCESS;

    while (!stop_requested) {
        udp_packet packet;

        int result = raw_udp_receive(raw_fd, receive_buffer,
                                     sizeof(receive_buffer), &packet);
        if (result == -1) {
            if (errno == EINTR)
                continue;

            perror("raw_udp_receive");
            exit_status = EXIT_FAILURE;
            break;
        }

        if (result == 0 || packet.dst_port != ECHO_SERVER_PORT)
            continue;

        echo_message message;
        if (echo_parse(packet.payload, packet.payload_size,
                       &message) == -1)
            continue;

        client_key key = make_key(&packet);

        if (message.type == ECHO_CLOSE) {
            if (message.payload_size == 0)
                print_close_message(key, remove_client(key));

            continue;
        }

        if (message.type != ECHO_TEXT ||
            message.payload_size > ECHO_MAX_TEXT)
            continue;

        client_node *client = get_or_add_client(key);
        if (client == NULL) {
            perror("calloc");
            exit_status = EXIT_FAILURE;
            break;
        }

        client->counter++;

        char number[32];
        int number_length = snprintf(number, sizeof(number), "%lu",
                                     client->counter);

        if (number_length < 0 ||
            (size_t)number_length >= sizeof(number)) {
            fprintf(stderr, "Не удалось сформировать номер сообщения\n");
            continue;
        }

        uint8_t reply_payload[ECHO_MAX_PAYLOAD];
        size_t reply_size =
            message.payload_size + 1 + (size_t)number_length;

        if (reply_size > sizeof(reply_payload)) {
            fprintf(stderr, "Слишком длинный ответ\n");
            continue;
        }

        memcpy(reply_payload, message.payload, message.payload_size);
        reply_payload[message.payload_size] = ' ';
        memcpy(reply_payload + message.payload_size + 1,
               number, (size_t)number_length);

        uint8_t reply_datagram[ECHO_MAX_DATAGRAM];
        size_t datagram_size =
            echo_build(reply_datagram, sizeof(reply_datagram),
                       ECHO_REPLY, reply_payload, reply_size);

        if (datagram_size == 0) {
            fprintf(stderr,
                    "Не удалось сформировать протокольный пакет\n");
            continue;
        }

        if (raw_udp_send(raw_fd, packet.dst_ip, ECHO_SERVER_PORT,
                         packet.src_ip, packet.src_port,
                         reply_datagram, datagram_size) == -1) {
            perror("raw_udp_send");
            continue;
        }

        char ip_text[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &packet.src_ip,
                  ip_text, sizeof(ip_text));

        printf("%s:%u #%lu: %.*s\n",
               ip_text, packet.src_port, client->counter,
               (int)message.payload_size,
               (const char *)message.payload);
    }

    close(raw_fd);
    free_all_clients();
    printf("Сервер завершил работу.\n");

    return exit_status;
}