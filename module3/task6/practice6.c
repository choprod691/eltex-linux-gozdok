#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#define PORT 7777             // общий порт всех клиентов
#define BUF_SIZE 1024         // размер сообщения
#define DEFAULT_BROADCAST "127.255.255.255"  // тесты на одной машине

// SIGINT только флаг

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
    sa.sa_flags = 0;
    if (sigaction(SIGINT, &sa, NULL) == -1) {
        perror("sigaction");
        exit(EXIT_FAILURE);
    }
}

// отправка сообщения всем

static void send_broadcast(int sock, const struct sockaddr_in *dest, const char *text)
{
    ssize_t n = sendto(sock, text, strlen(text) + 1, 0,
                       (const struct sockaddr *)dest, sizeof(*dest));
    if (n == -1)
        perror("sendto");
}

// разбор и печать чужого сообщения

static void handle_packet(char *buf, pid_t my_pid)
{
    // свои пакеты (broadcast возвращается отправителю) не показываем
    long sender = 0;
    if (sscanf(buf, "%*[^:]:%ld", &sender) == 1 && sender == (long)my_pid)
        return;

    if (strncmp(buf, "JOIN:", 5) == 0) {
        printf("\n>>> Участник %ld появился в сети\n> ", sender);
    } else if (strncmp(buf, "LEAVE:", 6) == 0) {
        printf("\n>>> Участник %ld вышел из сети\n> ", sender);
    } else if (strncmp(buf, "MSG:", 4) == 0) {
        char *text = strchr(buf + 4, ':');      // вторая ":" после pid
        if (text != NULL)
            printf("\n[%ld]: %s\n> ", sender, text + 1);
    } else {
        printf("\n(нераспознанный пакет проигнорирован)\n> ");
    }
    fflush(stdout);
}

int main(int argc, char **argv)
{
    const char *broadcast_addr = (argc == 2) ? argv[1] : DEFAULT_BROADCAST;
    if (argc > 2) {
        fprintf(stderr, "Использование: %s [broadcast-адрес]\n", argv[0]);
        return EXIT_FAILURE;
    }
    setup_sigint();
    pid_t my_pid = getpid();

    // создаём UDP-сокет
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock == -1) {
        perror("socket");
        return EXIT_FAILURE;
    }

    int yes = 1;
    // SO_BROADCAST - иначе sendto на broadcast-адрес даст EACCES
    if (setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes)) == -1) {
        perror("setsockopt SO_BROADCAST");
        close(sock);
        return EXIT_FAILURE;
    }
    // SO_REUSEADDR/SO_REUSEPORT - клиенты могут слушать один порт и получать свой broadcast
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) == -1)
        perror("setsockopt SO_REUSEADDR");
#ifdef SO_REUSEPORT
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEPORT, &yes, sizeof(yes)) == -1)
        perror("setsockopt SO_REUSEPORT");
#endif

    // слушаем порт 7777 на всех интерфейсах
    struct sockaddr_in local;
    memset(&local, 0, sizeof(local));
    local.sin_family = AF_INET;
    local.sin_port = htons(PORT);
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(sock, (struct sockaddr *)&local, sizeof(local)) == -1) {
        perror("bind");
        close(sock);
        return EXIT_FAILURE;
    }

    // адресат, broadcast-адрес и тот же порт
    struct sockaddr_in dest;
    memset(&dest, 0, sizeof(dest));
    dest.sin_family = AF_INET;
    dest.sin_port = htons(PORT);
    if (inet_pton(AF_INET, broadcast_addr, &dest.sin_addr) != 1) {
        fprintf(stderr, "Некорректный broadcast-адрес: %s\n", broadcast_addr);
        close(sock);
        return EXIT_FAILURE;
    }

    // приветствие всем
    char text[BUF_SIZE];
    snprintf(text, sizeof(text), "JOIN:%ld", (long)my_pid);
    send_broadcast(sock, &dest, text);

    printf("Вы в чате (pid=%ld, порт %d, broadcast %s).\n",
           (long)my_pid, PORT, broadcast_addr);
    printf("Печатайте сообщения. /quit, Ctrl+D или Ctrl+C — выход.\n> ");
    fflush(stdout);

    // poll на клавиатуре и сокете
    struct pollfd fds[2];
    fds[0].fd = STDIN_FILENO;
    fds[0].events = POLLIN;
    fds[1].fd = sock;
    fds[1].events = POLLIN;

    while (!stop_requested) {
        int ready = poll(fds, 2, -1);
        if (ready == -1) {
            if (errno == EINTR)
                continue;   // сигнал - проверим флаг
            perror("poll");
            break;
        }

        // пришёл сетевой пакет
        if (fds[1].revents & POLLIN) {
            char buf[BUF_SIZE];
            struct sockaddr_in from;
            socklen_t from_len = sizeof(from);
            ssize_t n = recvfrom(sock, buf, sizeof(buf) - 1, 0,
                                 (struct sockaddr *)&from, &from_len);
            if (n >= 0) {
                buf[n] = '\0';
                handle_packet(buf, my_pid);
            } else if (errno != EINTR) {
                perror("recvfrom");
            }
        }

        // пользователь что-то ввёл
        if (fds[0].revents & POLLIN) {
            char line[BUF_SIZE];
            if (fgets(line, sizeof(line), stdin) == NULL)
                break;                  // ctrl+d - выход
            line[strcspn(line, "\n")] = '\0';

            if (strcmp(line, "/quit") == 0)
                break;
            if (*line != '\0') {
                char msg[BUF_SIZE];
                int len = snprintf(msg, sizeof(msg), "MSG:%ld:%s",
                                   (long)my_pid, line);
                if (len < 0 || len >= BUF_SIZE) {
                    fprintf(stderr, "Сообщение слишком длинное, не отправлено\n");
                } else {
                    send_broadcast(sock, &dest, msg);
                }
            }
            printf("> ");
            fflush(stdout);
        }
    }

    // прощание всем
    snprintf(text, sizeof(text), "LEAVE:%ld", (long)my_pid);
    send_broadcast(sock, &dest, text);

    close(sock);
    printf("\nВы вышли из чата.\n");
    return EXIT_SUCCESS;
}