#include <errno.h>
#include <fcntl.h>
#include <mqueue.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define MSG_SIZE 256        // размер одного сообщения (mq_msgsize)
#define MAX_QUEUE_MSGS 10   // max сообщений в очереди (mq_maxmsg)
#define MAX_QNAME 80        // длина полного имени очереди
#define NORMAL_PRIO 0       // приоритет обычных сообщений
#define END_PRIO 31         // приоритет уведомления о завершении

// SIGINT (обработчик только ставит флаг)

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
    sa.sa_flags = 0;          // без SA_RESTART (poll должен прерываться)
    if (sigaction(SIGINT, &sa, NULL) == -1) {
        perror("sigaction");
        exit(EXIT_FAILURE);
    }
}

// имена очередей

// из имени "chat" или "/chat" делает "/chat_1" и "/chat_2"
static int build_names(const char *base, char *q1, char *q2)
{
    const char *body = (base[0] == '/') ? base + 1 : base;

    if (*body == '\0' || strchr(body, '/') != NULL) {
        fprintf(stderr, "Имя должно быть непустым и без '/' внутри (кроме первого)\n");
        return -1;
    }
    if (strlen(body) > MAX_QNAME - 4) {
        fprintf(stderr, "Слишком длинное базовое имя\n");
        return -1;
    }
    snprintf(q1, MAX_QNAME, "/%s_1", body);
    snprintf(q2, MAX_QNAME, "/%s_2", body);
    return 0;
}

// подключение (создатель или второй участник)

// открывает обе очереди и определяет роль процесса
// заполняет in/out и creator (1 = мы создали очереди)
static void open_queues(const char *q1, const char *q2,
                        mqd_t *in, mqd_t *out, int *creator)
{
    struct mq_attr attr;
    memset(&attr, 0, sizeof(attr));
    attr.mq_maxmsg = MAX_QUEUE_MSGS;
    attr.mq_msgsize = MSG_SIZE;

    // попытка 1 (создать приёмную очередь создателя)
    // O_EXCL = "если уже существует — ошибка EEXIST"
    *in = mq_open(q1, O_RDONLY | O_CREAT | O_EXCL, 0600, &attr);

    if (*in != (mqd_t)-1) {
        // мы первые (создаём и вторую очередь)
        *creator = 1;
        *out = mq_open(q2, O_WRONLY | O_CREAT | O_EXCL, 0600, &attr);
        if (*out == (mqd_t)-1) {
            perror("mq_open (создание _2)");
            // убираем то, что успели создать сами
            mq_close(*in);
            mq_unlink(q1);
            exit(EXIT_FAILURE);
        }
        printf("Очереди созданы: вы ПЕРВЫЙ участник (создатель).\n");
        return;
    }

    if (errno != EEXIST) {
        perror("mq_open (_1)");
        exit(EXIT_FAILURE);
    }

    // очереди уже есть (мы второй участник, направления зеркальные)
    *creator = 0;
    *out = mq_open(q1, O_WRONLY);
    if (*out == (mqd_t)-1) {
        perror("mq_open (отправка в _1)");
        exit(EXIT_FAILURE);
    }

    // создатель мог успеть создать _1, но ещё не _2
    // не меняем роль, а ждём появления _2 (до ~5 секунд)
    *in = (mqd_t)-1;
    for (int attempt = 0; attempt < 50; attempt++) {
        *in = mq_open(q2, O_RDONLY);
        if (*in != (mqd_t)-1)
            break;
        if (errno != ENOENT) {
            perror("mq_open (приём из _2)");
            mq_close(*out);
            exit(EXIT_FAILURE);
        }
        struct timespec pause = {0, 100 * 1000 * 1000};   /* 100 мс */
        nanosleep(&pause, NULL);
    }
    if (*in == (mqd_t)-1) {
        fprintf(stderr, "Не дождались создания очереди %s\n", q2);
        mq_close(*out);
        exit(EXIT_FAILURE);
    }
    printf("Очереди уже существовали: вы ВТОРОЙ участник.\n");
}

// основной цикл чата

// возвращает 1, если завершение инициировал собеседник (END_PRIO)
// 0, если завершаемся мы сами (/quit, EOF, SIGINT)
static int chat_loop(mqd_t in, mqd_t out)
{
    struct pollfd fds[2];
    fds[0].fd = STDIN_FILENO;   // клавиатура
    fds[0].events = POLLIN;
    fds[1].fd = (int)in;        // приёмная очередь (Linux: mqd_t — это fd)
    fds[1].events = POLLIN;

    printf("Печатайте сообщения и Enter. /quit, Ctrl+D или Ctrl+C — выход.\n> ");
    fflush(stdout);

    while (!stop_requested) {
        int ready = poll(fds, 2, -1);       // ждём оба источника сразу
        if (ready == -1) {
            if (errno == EINTR)
                continue;                   // сигнал (проверим stop_requested)
            perror("poll");
            break;
        }

        // пришло сообщение от собеседника
        if (fds[1].revents & POLLIN) {
            char buf[MSG_SIZE];
            unsigned prio = 0;
            ssize_t n = mq_receive(in, buf, MSG_SIZE, &prio);
            if (n >= 0) {
                if (prio == END_PRIO) {
                    printf("\nСобеседник завершил чат. Выходим.\n");
                    return 1;               // отвечать END не нужно
                }
                buf[n < MSG_SIZE ? n : MSG_SIZE - 1] = '\0';
                printf("\nСобеседник: %s\n> ", buf);
                fflush(stdout);
            } else if (errno != EINTR) {
                perror("mq_receive");
                break;
            }
        }

        // пользователь что-то ввёл
        if (fds[0].revents & POLLIN) {
            char line[MSG_SIZE];
            if (fgets(line, sizeof(line), stdin) == NULL) {
                printf("\nКонец ввода (Ctrl+D). Завершаем.\n");
                return 0;                   // локальное завершение
            }
            line[strcspn(line, "\n")] = '\0';   // убрать перевод строки

            if (strcmp(line, "/quit") == 0)
                return 0;                   // локальное завершение
            if (*line == '\0') {
                printf("> ");
                fflush(stdout);
                continue;
            }
            if (mq_send(out, line, strlen(line) + 1, NORMAL_PRIO) == -1) {
                if (errno == EINTR)
                    continue;               // сигнал обработаем наверху цикла
                perror("mq_send");
            }
            printf("> ");
            fflush(stdout);
        }
    }
    return 0;                               // выход по SIGINT — локальный
}

// мейн

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Использование: %s <базовое_имя_чата>\n", argv[0]);
        return EXIT_FAILURE;
    }

    char q1[MAX_QNAME], q2[MAX_QNAME];
    if (build_names(argv[1], q1, q2) == -1)
        return EXIT_FAILURE;

    setup_sigint();

    mqd_t in, out;
    int creator;
    open_queues(q1, q2, &in, &out, &creator);

    int remote_end = chat_loop(in, out);

    // если завершились мы — один раз уведомляем собеседника
    // если завершился он — не отвечаем
    if (!remote_end) {
        int rc;
        do {
            rc = mq_send(out, "", 1, END_PRIO);   // пустой текст, приоритет 31
        } while (rc == -1 && errno == EINTR);     // повтор, если прервали
        if (rc == -1)
            perror("mq_send (END)");
    }

    // Дескрипторы закрывают оба участника
    if (mq_close(in) == -1)
        perror("mq_close in");
    if (mq_close(out) == -1)
        perror("mq_close out");

    // удаляет очереди создатель (независимо от того кто вышел первым)
    // у собеседника открытые дескрипторы продолжат работать
    // поэтому END-уведомление успеет получить
    if (creator) {
        if (mq_unlink(q1) == -1)
            perror("mq_unlink _1");
        if (mq_unlink(q2) == -1)
            perror("mq_unlink _2");
        printf("Очереди удалены (вы были создателем).\n");
    }
    printf("Чат завершён.\n");
    return EXIT_SUCCESS;
}