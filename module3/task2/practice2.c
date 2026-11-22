#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define MAX_TEXT 512          // max размер текста сообщения
#define MAX_TOPIC 64          // max длина темы
#define KEY_FILE "/tmp/practice2_sysv.key"  // общий существующий файл для ftok
#define PROJECT_ID 'M'        // одинаковый идентификатор проекта для ftok
#define BROKER_TYPE 1         // mtype сообщений, адресованных брокеру
#define PUBLISH_PAUSE 2       // пауза издателя между сообщениями (сек)
#define SHUTDOWN_TIMEOUT 3    // сколько брокер ждёт освобождения очереди (сек)

// сообщение System V (обязательное поле mtype + текст)
struct message {
    long mtype;               // 1 = брокеру, pid = конкретному подписчику
    char mtext[MAX_TEXT + 1]; // +1: место под завершающий '\0' при любом n
};

//обработка SIGINT (обработчик только ставит флаг)

static volatile sig_atomic_t stop_requested = 0;

static void on_sigint(int sig)
{
    (void)sig;
    stop_requested = 1;   // kill/печать/удаление очереди здесь НЕЛЬЗЯ
}

static void setup_sigint(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_sigint;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;      // без SA_RESTART: msgrcv должен прерываться сигналом
    if (sigaction(SIGINT, &sa, NULL) == -1) {
        perror("sigaction");
        exit(EXIT_FAILURE);
    }
}

// общие вспомогательные функции

// все роли получают одинаковый ключ: одинаковые путь и PROJECT_ID
static key_t make_key(void)
{
    // ftok требует существующий файл (создаём его при первом обращении)
    int fd = open(KEY_FILE, O_RDWR | O_CREAT, 0600);
    if (fd == -1) {
        perror("open key file");
        exit(EXIT_FAILURE);
    }
    close(fd);

    key_t key = ftok(KEY_FILE, PROJECT_ID);
    if (key == (key_t)-1) {
        perror("ftok");
        exit(EXIT_FAILURE);
    }
    return key;
}

// подключение к существующей очереди (для издателя и подписчика)
static int connect_queue(void)
{
    int msqid = msgget(make_key(), 0600);   // без IPC_CREAT: брокер должен быть
    if (msqid == -1) {
        if (errno == ENOENT)
            fprintf(stderr, "Брокер не запущен (очереди нет). Сначала запустите -b.\n");
        else
            perror("msgget");
        exit(EXIT_FAILURE);
    }
    return msqid;
}

// отправка текстового сообщения (возвращает 0 при успехе, -1 при ошибке)
static int send_text(int msqid, long type, const char *text)
{
    size_t len = strlen(text);
    if (len > MAX_TEXT) {
        fprintf(stderr, "Сообщение слишком длинное (%zu байт), отклонено\n", len);
        return -1;
    }

    struct message msg;
    msg.mtype = type;
    memcpy(msg.mtext, text, len + 1);   /* вместе с '\0' */

    for (;;) {
        // msgsz = размер ТОЛЬКО текста (mtext), без mtype
        if (msgsnd(msqid, &msg, len + 1, 0) == 0)
            return 0;
        if (errno == EINTR) {
            if (stop_requested)
                return -1;            // нас попросили завершиться
            continue;                 // посторонний сигнал — просто повторим
        }
        if (errno == EIDRM || errno == EINVAL) {
            fprintf(stderr, "Очередь удалена брокером\n");
            return -1;
        }
        perror("msgsnd");
        return -1;
    }
}

// разбирает "command,pid,topic" (и payload после '\n' у send)
// ВНИМАНИЕ: режет строку на месте — передавайте рабочую копию текста
static int parse_message(char *text, char **cmd, long *pid, char **topic, char **payload)
{
    *payload = NULL;

    char *p1 = strchr(text, ',');
    if (p1 == NULL)
        return -1;
    *p1 = '\0';
    char *p2 = strchr(p1 + 1, ',');
    if (p2 == NULL)
        return -1;
    *p2 = '\0';

    *cmd = text;

    char *end = NULL;
    *pid = strtol(p1 + 1, &end, 10);
    if (end == p1 + 1 || *end != '\0' || *pid <= 0)
        return -1;                    /* PID должен быть положительным числом */

    *topic = p2 + 1;

    // у send тема заканчивается переводом строки, дальше — полезная нагрузка
    char *newline = strchr(*topic, '\n');
    if (newline != NULL) {
        *newline = '\0';
        *payload = newline + 1;
    }
    if (**topic == '\0')
        return -1;                    // пустая тема не допускается
    return 0;
}

// динамические списки брокера

struct subscription {
    pid_t pid;
    char topic[MAX_TOPIC];
};

static pid_t *publishers = NULL;                 // список издателей
static size_t publishers_count = 0, publishers_cap = 0;

static struct subscription *subs = NULL;         // список подписок
static size_t subs_count = 0, subs_cap = 0;

// увеличивает массив вдвое (или до 8 элементов, если он пуст)
static void *grow_array(void *ptr, size_t *capacity, size_t elem_size)
{
    size_t new_cap = (*capacity == 0) ? 8 : *capacity * 2;
    void *new_ptr = realloc(ptr, new_cap * elem_size);
    if (new_ptr == NULL) {
        perror("realloc");
        exit(EXIT_FAILURE);
    }
    *capacity = new_cap;
    return new_ptr;
}

static void remember_publisher(pid_t pid)
{
    for (size_t i = 0; i < publishers_count; i++)
        if (publishers[i] == pid)
            return;                              // уже в списке

    if (publishers_count == publishers_cap)
        publishers = grow_array(publishers, &publishers_cap, sizeof(*publishers));
    publishers[publishers_count++] = pid;
}

static void add_subscription(pid_t pid, const char *topic)
{
    for (size_t i = 0; i < subs_count; i++)
        if (subs[i].pid == pid && strcmp(subs[i].topic, topic) == 0)
            return;                              // дубликат не добавляем

    if (subs_count == subs_cap)
        subs = grow_array(subs, &subs_cap, sizeof(*subs));

    subs[subs_count].pid = pid;
    snprintf(subs[subs_count].topic, MAX_TOPIC, "%s", topic);
    subs_count++;
    printf("broker: подписчик %d подписался на \"%s\" (подписок: %zu)\n",
           pid, topic, subs_count);
}

static void remove_subscription(pid_t pid, const char *topic)
{
    for (size_t i = 0; i < subs_count; i++) {
        if (subs[i].pid == pid && strcmp(subs[i].topic, topic) == 0) {
            subs[i] = subs[subs_count - 1];      // последняя — на место удалённой
            subs_count--;
            printf("broker: подписчик %d отписался от \"%s\"\n", pid, topic);
            return;
        }
    }
}

// роль: брокер

static void run_broker(void)
{
    // IPC_CREAT | IPC_EXCL (создать, только если ещё нет)
    // EEXIST (очередь есть, второй брокер не нужен)
    int msqid = msgget(make_key(), IPC_CREAT | IPC_EXCL | 0600);
    if (msqid == -1) {
        if (errno == EEXIST)
            fprintf(stderr, "Брокер уже запущен (очередь существует). Завершаюсь.\n");
        else
            perror("msgget");
        exit(EXIT_FAILURE);
    }
    printf("broker: очередь создана (msqid=%d). Ctrl+C для завершения.\n", msqid);

    while (!stop_requested) {
        struct message msg;
        ssize_t n = msgrcv(msqid, &msg, MAX_TEXT, BROKER_TYPE, 0);
        if (n == -1) {
            if (errno == EINTR)
                continue;                 // сигнал (проверим stop_requested в while)
            if (errno == EIDRM || errno == EINVAL)
                break;                    // очередь удалили снаружи (ipcrm)
            perror("msgrcv");
            break;
        }
        msg.mtext[n] = '\0';

        // исходный текст сохраняем (его пересылаем подписчикам)
        // parse_message будет резать рабочую копию msg.mtext
        char original[MAX_TEXT + 1];
        memcpy(original, msg.mtext, (size_t)n + 1);

        char *cmd, *topic, *payload;
        long pid;
        if (parse_message(msg.mtext, &cmd, &pid, &topic, &payload) == -1) {
            fprintf(stderr, "broker: некорректное сообщение, отклонено\n");
            continue;
        }

        if (strcmp(cmd, "subscribe") == 0) {
            add_subscription((pid_t)pid, topic);
        } else if (strcmp(cmd, "unsubscribe") == 0) {
            remove_subscription((pid_t)pid, topic);
        } else if (strcmp(cmd, "send") == 0) {
            remember_publisher((pid_t)pid);   // издателя узнаём по первому send

            for (size_t i = 0; i < subs_count; i++) {
                if (strcmp(subs[i].topic, topic) != 0)
                    continue;                 // подписка - на другую тему
                if (send_text(msqid, subs[i].pid, original) == -1) {
                    stop_requested = 1;       // очередь исчезла - завершаемся
                    break;
                }
            }
        } else {
            fprintf(stderr, "broker: неизвестная команда \"%s\"\n", cmd);
        }
    }

    // штатное завершение (вне обработчика сигнала)
    printf("broker: завершение: рассылаю SIGINT клиентам\n");

    for (size_t i = 0; i < publishers_count; i++)
        if (kill(publishers[i], SIGINT) == -1 && errno != ESRCH)
            perror("kill publisher");         // ESRCH (процесс уже завершился)

    for (size_t i = 0; i < subs_count; i++)
        if (kill(subs[i].pid, SIGINT) == -1 && errno != ESRCH)
            perror("kill subscriber");

    // ждём освобождения очереди (не дольше SHUTDOWN_TIMEOUT секунд)
    // оставшиеся сообщения извлекаем ничего не пересылая
    time_t deadline = time(NULL) + SHUTDOWN_TIMEOUT;
    for (;;) {
        if (time(NULL) >= deadline)
            break;                            // таймаут

        struct message drop;
        ssize_t n = msgrcv(msqid, &drop, MAX_TEXT, 0, IPC_NOWAIT);
        if (n >= 0)
            continue;                         // выбросили одно — берём следующее
        if (errno == ENOMSG)
            break;                            // очередь пуста
        if (errno == EINTR)
            continue;
        if (errno == EIDRM || errno == EINVAL)
            break;                            // уже удалена
        perror("msgrcv при очистке");
        break;
    }

    if (msgctl(msqid, IPC_RMID, NULL) == -1 && errno != EINVAL && errno != EIDRM)
        perror("msgctl IPC_RMID");
    printf("broker: очередь удалена, завершаюсь\n");

    free(publishers);
    free(subs);
}

// роль: издатель

static void run_publisher(const char *topic)
{
    int msqid = connect_queue();
    printf("publisher[%d]: тема \"%s\", сообщение каждые %d сек. Ctrl+C для выхода.\n",
           getpid(), topic, PUBLISH_PAUSE);

    int counter = 0;
    while (!stop_requested) {
        char text[MAX_TEXT + 1];
        int len = snprintf(text, sizeof(text), "send,%d,%s\nСообщение №%d",
                           getpid(), topic, ++counter);
        if (len < 0 || len > MAX_TEXT) {
            fprintf(stderr, "publisher: сообщение не помещается в буфер\n");
            break;
        }
        if (send_text(msqid, BROKER_TYPE, text) == -1)
            break;                            // очередь удалили или Ctrl+C

        // Пауза между сообщениями (сигнал прервёт sleep, флаг — цикл)
        for (int i = 0; i < PUBLISH_PAUSE && !stop_requested; i++)
            sleep(1);
    }
    printf("publisher[%d]: завершаюсь\n", getpid());
}

// роль: подписчик

static void run_subscriber(char **topics, int topic_count)
{
    int msqid = connect_queue();
    pid_t pid = getpid();

    for (int i = 0; i < topic_count; i++) {
        char text[MAX_TEXT + 1];
        snprintf(text, sizeof(text), "subscribe,%d,%s", pid, topics[i]);
        if (send_text(msqid, BROKER_TYPE, text) == -1)
            exit(EXIT_FAILURE);
    }
    printf("subscriber[%d]: подписан, жду сообщения. Ctrl+C для выхода.\n", pid);

    int queue_alive = 1;
    while (!stop_requested) {
        struct message msg;
        // читаем сообщения с mtype = наш PID
        ssize_t n = msgrcv(msqid, &msg, MAX_TEXT, (long)pid, 0);
        if (n == -1) {
            if (errno == EINTR)
                continue;
            if (errno == EIDRM || errno == EINVAL) {
                printf("subscriber[%d]: очередь удалена брокером\n", pid);
                queue_alive = 0;
                break;
            }
            perror("msgrcv");
            break;
        }
        msg.mtext[n] = '\0';

        char *cmd, *topic, *payload;
        long publisher;
        if (parse_message(msg.mtext, &cmd, &publisher, &topic, &payload) == -1 ||
            strcmp(cmd, "send") != 0) {
            fprintf(stderr, "subscriber: непонятное сообщение, пропущено\n");
            continue;
        }
        printf("subscriber[%d]: тема \"%s\", издатель %ld: %s\n",
               pid, topic, publisher, payload != NULL ? payload : "");
    }

    // штатно отписываемся (если очередь ещё существует)
    if (queue_alive) {
        for (int i = 0; i < topic_count; i++) {
            char text[MAX_TEXT + 1];
            snprintf(text, sizeof(text), "unsubscribe,%d,%s", pid, topics[i]);
            send_text(msqid, BROKER_TYPE, text);   // ошибка здесь не критична
        }
    }
    printf("subscriber[%d]: завершаюсь\n", pid);
}

// аргументы

static int check_topic(const char *topic)
{
    if (*topic == '\0' || strlen(topic) >= MAX_TOPIC ||
        strchr(topic, ',') != NULL || strchr(topic, '\n') != NULL) {
        fprintf(stderr, "Некорректная тема \"%s\" (пустая, длинная или с ','/переводом строки)\n",
                topic);
        return -1;
    }
    return 0;
}

static void print_usage(const char *prog)
{
    fprintf(stderr,
            "Использование:\n"
            "  %s -b                      брокер\n"
            "  %s -p <тема>               издатель\n"
            "  %s -s <тема1> [тема2 ...]  подписчик\n", prog, prog, prog);
}

int main(int argc, char **argv)
{
    setup_sigint();

    if (argc >= 2 && strcmp(argv[1], "-b") == 0 && argc == 2) {
        run_broker();
    } else if (argc == 3 && strcmp(argv[1], "-p") == 0) {
        if (check_topic(argv[2]) == -1)
            return EXIT_FAILURE;
        run_publisher(argv[2]);
    } else if (argc >= 3 && strcmp(argv[1], "-s") == 0) {
        for (int i = 2; i < argc; i++)
            if (check_topic(argv[i]) == -1)
                return EXIT_FAILURE;
        run_subscriber(&argv[2], argc - 2);
    } else {
        print_usage(argv[0]);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}