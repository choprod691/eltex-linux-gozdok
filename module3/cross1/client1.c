#include "raw_echo1.h"

#include <arpa/inet.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

static int parse_port(const char *text, uint16_t *port)
{
    char *end = NULL;
    errno = 0;

    unsigned long value = strtoul(text, &end, 10);

    if (errno != 0 || end == text || *end != '\0' ||
        value == 0 || value > 65535)
        return -1;

    *port = (uint16_t)value;
    return 0;
}

static int send_close(int raw_fd, struct in_addr client_ip,
                      uint16_t client_port, struct in_addr server_ip)
{
    uint8_t datagram[ECHO_MAX_DATAGRAM];

    size_t size = echo_build(datagram, sizeof(datagram),
                             ECHO_CLOSE, NULL, 0);
    if (size == 0) {
        fprintf(stderr, "Не удалось сформировать CLOSE\n");
        return -1;
    }

    return raw_udp_send(raw_fd, client_ip, client_port,
                        server_ip, ECHO_SERVER_PORT,
                        datagram, size);
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr,
                "Использование: sudo %s "
                "<IP_сервера> <IP_клиента> <порт_клиента>\n"
                "Пример: sudo %s 127.0.0.1 127.0.0.1 41001\n",
                argv[0], argv[0]);

        return EXIT_FAILURE;
    }

    struct in_addr server_ip;
    struct in_addr client_ip;
    uint16_t client_port;

    if (inet_pton(AF_INET, argv[1], &server_ip) != 1 ||
        inet_pton(AF_INET, argv[2], &client_ip) != 1) {
        fprintf(stderr,
                "IP-адреса должны быть в формате IPv4, "
                "например 127.0.0.1\n");

        return EXIT_FAILURE;
    }

    if (parse_port(argv[3], &client_port) == -1 ||
        client_port == ECHO_SERVER_PORT) {
        fprintf(stderr, "Порт клиента: число 1..65535, кроме %d\n",
                ECHO_SERVER_PORT);

        return EXIT_FAILURE;
    }

    setup_signals();

    int raw_fd = raw_udp_open();
    if (raw_fd == -1) {
        if (errno == EPERM)
            fprintf(stderr, "Нужны права root: запустите через sudo\n");
        else
            perror("raw_udp_open");

        return EXIT_FAILURE;
    }

    printf("Клиент %s:%u -> сервер на порт %d.\n",
           argv[2], client_port, ECHO_SERVER_PORT);
    printf("Вводите сообщения. Для выхода: /quit, Ctrl+D или Ctrl+C.\n");

    char *line = NULL;
    size_t line_capacity = 0;
    uint8_t receive_buffer[RAW_UDP_BUFFER_SIZE];
    int running = 1;
    int exit_status = EXIT_SUCCESS;

    while (running && !stop_requested) {
        struct pollfd fds[2];

        fds[0].fd = STDIN_FILENO;
        fds[0].events = POLLIN;
        fds[0].revents = 0;

        fds[1].fd = raw_fd;
        fds[1].events = POLLIN;
        fds[1].revents = 0;

        int ready = poll(fds, 2, -1);
        if (ready == -1) {
            if (errno == EINTR)
                continue;

            perror("poll");
            exit_status = EXIT_FAILURE;
            break;
        }

        if (fds[1].revents & POLLIN) {
            udp_packet packet;

            int result = raw_udp_receive(raw_fd, receive_buffer,
                                         sizeof(receive_buffer),
                                         &packet);
            if (result == -1) {
                if (errno != EINTR) {
                    perror("raw_udp_receive");
                    exit_status = EXIT_FAILURE;
                    break;
                }
            } else if (result == 1 &&
                       packet.src_ip.s_addr == server_ip.s_addr &&
                       packet.dst_ip.s_addr == client_ip.s_addr &&
                       packet.src_port == ECHO_SERVER_PORT &&
                       packet.dst_port == client_port) {
                echo_message message;

                if (echo_parse(packet.payload, packet.payload_size,
                               &message) == 0 &&
                    message.type == ECHO_REPLY) {
                    printf("Ответ: %.*s\n",
                           (int)message.payload_size,
                           (const char *)message.payload);
                }
            }
        }

        if (fds[0].revents & (POLLIN | POLLHUP)) {
            ssize_t length = getline(&line, &line_capacity, stdin);

            if (length == -1) {
                running = 0;
                break;
            }

            if (length > 0 && line[length - 1] == '\n')
                line[--length] = '\0';

            if (length > 0 && line[length - 1] == '\r')
                line[--length] = '\0';

            if (length == 0)
                continue;

            if (strcmp(line, "/quit") == 0) {
                running = 0;
                break;
            }

            if (length > ECHO_MAX_TEXT) {
                fprintf(stderr,
                        "Сообщение слишком длинное: максимум %d байт\n",
                        ECHO_MAX_TEXT);

                continue;
            }

            uint8_t datagram[ECHO_MAX_DATAGRAM];

            size_t size = echo_build(datagram, sizeof(datagram),
                                     ECHO_TEXT, line, (size_t)length);
            if (size == 0) {
                fprintf(stderr, "Не удалось сформировать сообщение\n");
                continue;
            }

            if (raw_udp_send(raw_fd, client_ip, client_port,
                             server_ip, ECHO_SERVER_PORT,
                             datagram, size) == -1) {
                perror("raw_udp_send");
                continue;
            }

            printf("Отправлено: %s\n", line);
        }

        if (fds[0].revents & (POLLERR | POLLNVAL)) {
            fprintf(stderr, "Ошибка стандартного ввода\n");
            exit_status = EXIT_FAILURE;
            break;
        }
    }

    /* CLOSE отправляем после /quit, EOF, SIGINT и SIGTERM. */
    if (send_close(raw_fd, client_ip, client_port, server_ip) == -1) {
        perror("send CLOSE");
        exit_status = EXIT_FAILURE;
    } else {
        printf("Сообщение CLOSE отправлено серверу.\n");
    }

    free(line);
    close(raw_fd);
    printf("Клиент завершил работу.\n");

    return exit_status;
}