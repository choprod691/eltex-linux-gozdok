#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include "protocol7.h"

#define LINE_SIZE 1024

// SIGINT обработчик только ставит флаг

static volatile sig_atomic_t stop_requested = 0;

static void on_sigint(int sig)
{
    (void)sig;
    stop_requested = 1;
}

static void setup_sigint(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_sigint;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;          // без SA_RESTART, poll должен прерываться
    if (sigaction(SIGINT, &sa, NULL) == -1) {
        perror("sigaction");
        exit(EXIT_FAILURE);
    }
}

// низкоуровневые отправки

// TCP поток, write может записать часть данных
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

// отправить одно сообщение целиком (заголовок + payload)
static int send_message(int sock, uint32_t type, const char *payload, uint32_t size)
{
    struct msg_header hdr;
    hdr.type = htonl(type);
    hdr.size = htonl(size);
    if (write_full(sock, &hdr, sizeof(hdr)) == -1)
        return -1;
    if (write_full(sock, payload, size) == -1)
        return -1;
    return 0;
}

// команда /file <путь>: "имя\nфайл\n" + байты файла
static void send_file(int sock, const char *my_name, const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd == -1) {
        perror("open");
        return;
    }

    struct stat st;
    if (fstat(fd, &st) == -1) {
        perror("fstat");
        close(fd);
        return;
    }

    // имя файла без каталогов: "dir/a.txt" -> "a.txt"
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;

    char first[LINE_SIZE], second[LINE_SIZE];
    int n1 = snprintf(first, sizeof(first), "%s\n", my_name);
    int n2 = snprintf(second, sizeof(second), "%s\n", base);

    uint64_t total = (uint64_t)n1 + (uint64_t)n2 + (uint64_t)st.st_size;
    if (total > MAX_PAYLOAD) {
        fprintf(stderr, "Файл слишком большой для нашего протокола\n");
        close(fd);
        return;
    }

    struct msg_header hdr;
    hdr.type = htonl(MSG_FILE);
    hdr.size = htonl((uint32_t)total);
    if (write_full(sock, &hdr, sizeof(hdr)) == -1 ||
        write_full(sock, first, (size_t)n1) == -1 ||
        write_full(sock, second, (size_t)n2) == -1) {
        perror("send_file: заголовок");
        close(fd);
        return;
    }

    // само содержимое файла блоками, не загружая его целиком в память
    char buf[4096];
    ssize_t n;
    while ((n = read(fd, buf, sizeof(buf))) > 0) {
        if (write_full(sock, buf, (size_t)n) == -1) {
            perror("send_file: данные");
            break;
        }
    }
    if (n == -1)
        perror("read file");

    close(fd);
    printf("Файл %s отправлен (%lld байт)\n", base, (long long)st.st_size);
}

// обработка одного входящего сообщения

static void handle_message(uint32_t type, char *payload, uint32_t size)
{
    if (type == MSG_JOIN) {
        printf("\n>>> %s появился в сети\n> ", payload);
    } else if (type == MSG_LEAVE) {
        printf("\n>>> %s вышел из сети\n> ", payload);
    } else if (type == MSG_TEXT) {
        printf("\n%s\n> ", payload);
    } else if (type == MSG_FILE) {
        // payload: "имя\nфайл\n<байты файла>", разбираем по size, а не по strlen
        char *name_end = memchr(payload, '\n', size);
        if (name_end == NULL)
            return;
        char *file_start = name_end + 1;
        size_t left = size - (uint32_t)(file_start - payload);
        char *file_end = memchr(file_start, '\n', left);
        if (file_end == NULL)
            return;

        *name_end = '\0';
        *file_end = '\0';
        const char *data = file_end + 1;
        size_t data_size = size - (uint32_t)(data - payload);

        const char *base = strrchr(file_start, '/');
        base = base ? base + 1 : file_start;

        char out_name[LINE_SIZE];
        snprintf(out_name, sizeof(out_name), "received_%s", base);

        int fd = open(out_name, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd == -1) {
            perror("open received");
            return;
        }
        if (write_full(fd, data, data_size) == -1)
            perror("write received");
        close(fd);

        printf("\n>>> %s прислал файл %s (%zu байт), сохранён как %s\n> ",
               payload, file_start, data_size, out_name);
    }
    fflush(stdout);
}

// мейн

int main(int argc, char **argv)
{
    const char *host = (argc == 2) ? argv[1] : "127.0.0.1";
    if (argc > 2) {
        fprintf(stderr, "Использование: %s [ip-сервера]\n", argv[0]);
        return EXIT_FAILURE;
    }
    setup_sigint();

    // подключаемся к серверу
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock == -1) {
        perror("socket");
        return EXIT_FAILURE;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(PORT7);
    if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) {
        fprintf(stderr, "Некорректный IP: %s\n", host);
        close(sock);
        return EXIT_FAILURE;
    }
    if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) == -1) {
        perror("connect (сервер запущен?)");
        close(sock);
        return EXIT_FAILURE;
    }

    // представляемся серверу
    char my_name[64];
    snprintf(my_name, sizeof(my_name), "user%ld", (long)getpid());
    if (send_message(sock, MSG_JOIN, my_name, (uint32_t)strlen(my_name) + 1) == -1) {
        perror("send JOIN");
        close(sock);
        return EXIT_FAILURE;
    }
    printf("Вы %s. /file <путь> — отправить файл, /quit, Ctrl+D или Ctrl+C — выход.\n> ",
           my_name);
    fflush(stdout);

    // буфер входного потока (накапливаем байты и делим на сообщения)
    size_t cap = 8192, len = 0;
    char *buf = malloc(cap);
    if (buf == NULL) {
        perror("malloc");
        close(sock);
        return EXIT_FAILURE;
    }

    struct pollfd fds[2];
    fds[0].fd = STDIN_FILENO;
    fds[0].events = POLLIN;
    fds[1].fd = sock;
    fds[1].events = POLLIN;

    int running = 1;
    while (running && !stop_requested) {
        int ready = poll(fds, 2, -1);
        if (ready == -1) {
            if (errno == EINTR)
                continue;               // сигнал - проверяем stop_requested
            perror("poll");
            break;
        }

        // данные от сервера
        if (fds[1].revents & POLLIN) {
            if (cap - len < 4096) {
                cap *= 2;
                char *bigger = realloc(buf, cap);
                if (bigger == NULL) {
                    perror("realloc");
                    break;
                }
                buf = bigger;
            }
            ssize_t got = read(sock, buf + len, cap - len);
            if (got <= 0) {
                printf("\nСервер закрыл соединение.\n");
                break;
            }
            len += (size_t)got;

            // извлекаем все полные сообщения из буфера
            for (;;) {
                if (len < sizeof(struct msg_header))
                    break;

                struct msg_header hdr;
                memcpy(&hdr, buf, sizeof(hdr));
                uint32_t type = ntohl(hdr.type);
                uint32_t size = ntohl(hdr.size);

                if (size > MAX_PAYLOAD) {
                    fprintf(stderr, "Мусорный размер от сервера, выходим\n");
                    running = 0;
                    break;
                }
                if (len < sizeof(hdr) + size)
                    break;              // сообщение ещё приходит

                handle_message(type, buf + sizeof(hdr), size);

                size_t used = sizeof(hdr) + size;
                memmove(buf, buf + used, len - used);
                len -= used;
            }
        }

        // ввод с клавиатуры
        if (fds[0].revents & POLLIN) {
            char line[LINE_SIZE];
            if (fgets(line, sizeof(line), stdin) == NULL)
                break;                  /* Ctrl+D */
            line[strcspn(line, "\n")] = '\0';

            if (strcmp(line, "/quit") == 0) {
                break;
            } else if (strncmp(line, "/file ", 6) == 0) {
                send_file(sock, my_name, line + 6);
            } else if (*line != '\0') {
                char text[LINE_SIZE + 80];
                int n = snprintf(text, sizeof(text), "%s: %s", my_name, line);
                if (n > 0)
                    send_message(sock, MSG_TEXT, text, (uint32_t)n + 1);
            }
            printf("> ");
            fflush(stdout);
        }
    }

    close(sock);        // сервер заметит закрытие и разошлёт LEAVE
    free(buf);
    printf("\nВы вышли из чата.\n");
    return EXIT_SUCCESS;
}