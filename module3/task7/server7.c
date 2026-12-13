#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include "protocol7.h"

#define MAX_CLIENTS 64
#define MAX_EVENTS 32
#define READ_CHUNK 4096

struct client {
    int fd;
    char name[64];        // узнаём из JOIN
    char *buf;            // накопитель входного потока
    size_t len, cap;      // занято и ёмкость буфера
};

static struct client clients[MAX_CLIENTS];
static int client_count = 0;

static volatile sig_atomic_t stop_requested = 0;
static void on_sigint(int sig) { (void)sig; stop_requested = 1; }

static void setup_sigint(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_sigint;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, NULL);
}

// TCP поток, write может записать часть
static int write_full(int fd, const void *buf, size_t size)
{
    size_t done = 0;
    while (done < size) {
        ssize_t n = write(fd, (const char *)buf + done, size - done);
        if (n > 0) {
            done += (size_t)n;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            return -1;
        }
    }
    return 0;
}

// переслать сообщение всем, кроме отправителя
static void forward_message(int sender_fd, uint32_t type,
                            const char *payload, uint32_t size)
{
    struct msg_header hdr;
    hdr.type = htonl(type);
    hdr.size = htonl(size);

    for (int i = 0; i < client_count; i++) {
        if (clients[i].fd == sender_fd)
            continue;
        if (write_full(clients[i].fd, &hdr, sizeof(hdr)) == -1 ||
            write_full(clients[i].fd, payload, size) == -1)
            perror("forward: клиент недоступен, будет отключён при чтении");
    }
}

// отключение клиента, убрать из epoll/списка и сообщить остальным LEAVE
static void drop_client(int epfd, int index)
{
    printf("server: отключился fd=%d (%s)\n",
           clients[index].fd, clients[index].name);

    if (clients[index].name[0] != '\0')
        forward_message(clients[index].fd, MSG_LEAVE,
                        clients[index].name, (uint32_t)strlen(clients[index].name) + 1);

    epoll_ctl(epfd, EPOLL_CTL_DEL, clients[index].fd, NULL);
    close(clients[index].fd);
    free(clients[index].buf);
    clients[index] = clients[client_count - 1];   // последний - на его место
    client_count--;
}

// разбор полных сообщений из буфера клиента
static void process_buffer(int epfd, int index)
{
    struct client *c = &clients[index];
    (void)epfd;

    for (;;) {
        if (c->len < sizeof(struct msg_header))
            return;                                   // заголовок ещё не весь

        struct msg_header hdr;
        memcpy(&hdr, c->buf, sizeof(hdr));
        uint32_t type = ntohl(hdr.type);
        uint32_t size = ntohl(hdr.size);

        if (size > MAX_PAYLOAD) {
            fprintf(stderr, "server: мусорный size=%u, клиент отключён\n", size);
            drop_client(epfd, index);
            return;
        }
        if (c->len < sizeof(hdr) + size)
            return;                                   // payload ещё не весь

        const char *payload = c->buf + sizeof(hdr);

        if (type == MSG_JOIN) {
            snprintf(c->name, sizeof(c->name), "%.*s", (int)size - 1, payload);
            printf("server: %s в сети (fd=%d)\n", c->name, c->fd);
        }
        // JOIN/TEXT/FILE пересылаем остальным в исходном виде
        forward_message(c->fd, type, payload, size);

        // убираем обработанное сообщение из начала буфера
        size_t used = sizeof(hdr) + size;
        memmove(c->buf, c->buf + used, c->len - used);
        c->len -= used;
    }
}

int main(void)
{
    setup_sigint();

    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd == -1) { perror("socket"); return EXIT_FAILURE; }

    int yes = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(PORT7);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)) == -1 ||
        listen(listen_fd, 16) == -1) {
        perror("bind/listen");
        return EXIT_FAILURE;
    }

    int epfd = epoll_create1(0);
    if (epfd == -1) { perror("epoll_create1"); return EXIT_FAILURE; }

    struct epoll_event ev;
    ev.events = EPOLLIN;
    ev.data.fd = listen_fd;
    epoll_ctl(epfd, EPOLL_CTL_ADD, listen_fd, &ev);
    printf("server: слушаю порт %d. Ctrl+C для выхода.\n", PORT7);

    struct epoll_event events[MAX_EVENTS];
    while (!stop_requested) {
        int n = epoll_wait(epfd, events, MAX_EVENTS, -1);
        if (n == -1) {
            if (errno == EINTR) continue;
            perror("epoll_wait");
            break;
        }

        for (int i = 0; i < n; i++) {
            int fd = events[i].data.fd;

            if (fd == listen_fd) {
                // новое подключение (level-triggered, если несколько, epoll_wait напомнит ещё раз)
                int conn = accept(listen_fd, NULL, NULL);
                if (conn == -1) { perror("accept"); continue; }
                if (client_count == MAX_CLIENTS) {
                    fprintf(stderr, "server: переполнен, клиент отклонён\n");
                    close(conn);
                    continue;
                }
                struct client *c = &clients[client_count++];
                c->fd = conn;
                c->name[0] = '\0';
                c->cap = READ_CHUNK;
                c->len = 0;
                c->buf = malloc(c->cap);
                if (c->buf == NULL) { perror("malloc"); close(conn); client_count--; continue; }

                ev.events = EPOLLIN;
                ev.data.fd = conn;
                epoll_ctl(epfd, EPOLL_CTL_ADD, conn, &ev);
                printf("server: новое подключение fd=%d\n", conn);
                continue;
            }

            // данные от существующего клиента, находим его по fd
            int index = -1;
            for (int k = 0; k < client_count; k++)
                if (clients[k].fd == fd) { index = k; break; }
            if (index == -1)
                continue;

            struct client *c = &clients[index];
            if (c->cap - c->len < READ_CHUNK) {
                c->cap *= 2;
                char *bigger = realloc(c->buf, c->cap);
                if (bigger == NULL) { perror("realloc"); drop_client(epfd, index); continue; }
                c->buf = bigger;
            }

            ssize_t got = read(fd, c->buf + c->len, c->cap - c->len);
            if (got > 0) {
                c->len += (size_t)got;
                process_buffer(epfd, index);
            } else if (got == 0) {
                drop_client(epfd, index);          // клиент закрыл соединение
            } else if (errno != EINTR) {
                perror("read");
                drop_client(epfd, index);
            }
        }
    }

    for (int i = 0; i < client_count; i++) {
        close(clients[i].fd);
        free(clients[i].buf);
    }
    close(listen_fd);
    close(epfd);
    printf("server: завершаюсь\n");
    return EXIT_SUCCESS;
}