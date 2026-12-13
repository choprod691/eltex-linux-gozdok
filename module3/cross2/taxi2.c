#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <mqueue.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/timerfd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define INPUT_SIZE 256
#define QUEUE_NAME_SIZE 128
#define QUEUE_MAX_MESSAGES 10
#define NORMAL_PRIORITY 0
#define STOP_PRIORITY 31

typedef enum {
    MSG_TASK = 1,
    MSG_STATUS_REQUEST = 2,
    MSG_STOP = 3,
    MSG_STARTED = 4,
    MSG_AVAILABLE = 5,
    MSG_BUSY = 6,
    MSG_FINISHED = 7
} message_type;

typedef struct {
    int type;
    pid_t driver_pid;
    int seconds;
} taxi_message;

typedef struct {
    pid_t pid;
    mqd_t command_queue;
} driver_info;

static driver_info *drivers = NULL;
static size_t driver_count = 0;
static size_t driver_capacity = 0;

static mqd_t reply_queue = (mqd_t)-1;
static char reply_queue_name[QUEUE_NAME_SIZE];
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

static void make_reply_queue_name(pid_t cli_pid, char *name, size_t size)
{
    snprintf(name, size, "/taxi2_%u_%d_replies",
             (unsigned)getuid(), cli_pid);
}

static void make_driver_queue_name(pid_t cli_pid, pid_t driver_pid,
                                   char *name, size_t size)
{
    snprintf(name, size, "/taxi2_%u_%d_%d_commands",
             (unsigned)getuid(), cli_pid, driver_pid);
}

static struct mq_attr make_queue_attributes(void)
{
    struct mq_attr attr;
    memset(&attr, 0, sizeof(attr));
    attr.mq_maxmsg = QUEUE_MAX_MESSAGES;
    attr.mq_msgsize = sizeof(taxi_message);
    return attr;
}

static mqd_t create_queue(const char *name)
{
    struct mq_attr attr = make_queue_attributes();

    // имя содержит pid текущего cli
    mq_unlink(name);

    return mq_open(name, O_CREAT | O_EXCL | O_RDWR, 0600, &attr);
}

static int send_message(mqd_t queue, message_type type,
                        pid_t driver_pid, int seconds, unsigned priority)
{
    taxi_message message = {
        .type = type,
        .driver_pid = driver_pid,
        .seconds = seconds
    };

    if (mq_send(queue, (const char *)&message,
                sizeof(message), priority) == -1) {
        perror("mq_send");
        return -1;
    }

    return 0;
}

static driver_info *find_driver(pid_t pid)
{
    for (size_t i = 0; i < driver_count; i++) {
        if (drivers[i].pid == pid)
            return &drivers[i];
    }

    return NULL;
}

static int add_driver(pid_t pid, mqd_t command_queue)
{
    if (driver_count == driver_capacity) {
        size_t new_capacity =
            (driver_capacity == 0) ? 8 : driver_capacity * 2;

        driver_info *bigger =
            realloc(drivers, new_capacity * sizeof(*drivers));

        if (bigger == NULL)
            return -1;

        drivers = bigger;
        driver_capacity = new_capacity;
    }

    drivers[driver_count].pid = pid;
    drivers[driver_count].command_queue = command_queue;
    driver_count++;

    return 0;
}

static mqd_t open_command_queue_with_retry(const char *name)
{
    const struct timespec pause = {
        .tv_sec = 0,
        .tv_nsec = 100000000L       // 100 миллисекунд
    };

    for (int attempt = 0; attempt < 50 && !stop_requested; attempt++) {
        mqd_t queue = mq_open(name, O_RDWR);

        if (queue != (mqd_t)-1)
            return queue;

        if (errno != ENOENT)
            return (mqd_t)-1;

        // родитель создаёт очередь сразу после fork
           
        nanosleep(&pause, NULL);
    }

    errno = ETIMEDOUT;
    return (mqd_t)-1;
}

static int remaining_seconds(int timer_fd, int *seconds)
{
    struct itimerspec remaining;

    if (timerfd_gettime(timer_fd, &remaining) == -1)
        return -1;

    if (remaining.it_value.tv_sec == 0 &&
        remaining.it_value.tv_nsec == 0) {
        *seconds = 0;
        return 0;
    }

    time_t value = remaining.it_value.tv_sec;

    if (remaining.it_value.tv_nsec > 0)
        value++;                    // округляем оставшееся время вверх

    *seconds = (value > INT_MAX) ? INT_MAX : (int)value;
    return 0;
}

static void send_driver_reply(mqd_t replies,
                              message_type type, int seconds)
{
    send_message(replies, type, getpid(), seconds, NORMAL_PRIORITY);
}

static void consume_timer_expiration(int timer_fd, mqd_t replies,
                                     int *task_active)
{
    uint64_t expirations = 0;
    ssize_t size = read(timer_fd, &expirations, sizeof(expirations));

    if (size == -1) {
        if (errno != EAGAIN)
            perror("read(timerfd)");

        return;
    }

    if (size != sizeof(expirations)) {
        fprintf(stderr, "Неожиданный размер данных timerfd\n");
        return;
    }

    if (*task_active) {
        *task_active = 0;
        send_driver_reply(replies, MSG_FINISHED, 0);
    }
}

static int start_task_timer(int timer_fd, int seconds)
{
    struct itimerspec timer;
    memset(&timer, 0, sizeof(timer));
    timer.it_value.tv_sec = seconds;

    return timerfd_settime(timer_fd, 0, &timer, NULL);
}

static int driver_loop(pid_t cli_pid, mqd_t replies)
{
    char queue_name[QUEUE_NAME_SIZE];

    make_driver_queue_name(cli_pid, getpid(),
                           queue_name, sizeof(queue_name));

    mqd_t commands = open_command_queue_with_retry(queue_name);
    if (commands == (mqd_t)-1) {
        perror("driver mq_open");
        return EXIT_FAILURE;
    }

    int timer_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK);
    if (timer_fd == -1) {
        perror("timerfd_create");
        mq_close(commands);
        return EXIT_FAILURE;
    }

    int task_active = 0;
    int running = 1;
    int exit_status = EXIT_SUCCESS;

    while (running && !stop_requested) {
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(commands, &read_fds);
        FD_SET(timer_fd, &read_fds);

        int max_fd = (commands > timer_fd) ? commands : timer_fd;

        int ready = select(max_fd + 1, &read_fds, NULL, NULL, NULL);
        if (ready == -1) {
            if (errno == EINTR)
                continue;

            perror("driver select");
            exit_status = EXIT_FAILURE;
            break;
        }

        // обрабатываем таймер, чтобы задача не была ошибочно показана как Busy
        if (FD_ISSET(timer_fd, &read_fds))
            consume_timer_expiration(timer_fd, replies, &task_active);

        if (FD_ISSET(commands, &read_fds)) {
            taxi_message message;

            ssize_t size = mq_receive(commands, (char *)&message,
                                      sizeof(message), NULL);
            if (size == -1) {
                if (errno == EINTR)
                    continue;

                perror("driver mq_receive");
                exit_status = EXIT_FAILURE;
                break;
            }

            if (size != sizeof(message)) {
                fprintf(stderr,
                        "Получено сообщение неправильного размера\n");
                continue;
            }

            if (message.type == MSG_STOP) {
                running = 0;
                break;
            }

            int left = 0;
            if (remaining_seconds(timer_fd, &left) == -1) {
                perror("timerfd_gettime");
                exit_status = EXIT_FAILURE;
                break;
            }

            // если время вышло, но событие таймера ещё не обработано, задача считается завершённой
            if (task_active && left == 0) {
                consume_timer_expiration(timer_fd, replies, &task_active);
                task_active = 0;
            }

            if (message.type == MSG_TASK) {
                if (task_active && left > 0) {
                    send_driver_reply(replies, MSG_BUSY, left);
                    continue;
                }

                if (start_task_timer(timer_fd, message.seconds) == -1) {
                    perror("timerfd_settime");
                    exit_status = EXIT_FAILURE;
                    break;
                }

                task_active = 1;
                send_driver_reply(replies, MSG_STARTED, message.seconds);
            } else if (message.type == MSG_STATUS_REQUEST) {
                if (task_active && left > 0)
                    send_driver_reply(replies, MSG_BUSY, left);
                else
                    send_driver_reply(replies, MSG_AVAILABLE, 0);
            }
        }
    }

    close(timer_fd);
    mq_close(commands);
    mq_close(replies);

    return exit_status;
}

static int create_driver(void)
{
    pid_t pid = fork();

    if (pid == -1) {
        perror("fork");
        return -1;
    }

    if (pid == 0) {
        // ребёнку не нужны очереди старших братьев, унаследованные от cli
        for (size_t i = 0; i < driver_count; i++)
            mq_close(drivers[i].command_queue);

        int status = driver_loop(getppid(), reply_queue);
        _exit(status);
    }

    char queue_name[QUEUE_NAME_SIZE];
    make_driver_queue_name(getpid(), pid,
                           queue_name, sizeof(queue_name));

    mqd_t command_queue = create_queue(queue_name);

    if (command_queue == (mqd_t)-1 ||
        add_driver(pid, command_queue) == -1) {
        if (command_queue == (mqd_t)-1)
            perror("mq_open(driver)");
        else
            perror("realloc");

        if (command_queue != (mqd_t)-1) {
            mq_close(command_queue);
            mq_unlink(queue_name);
        }

        kill(pid, SIGKILL);
        waitpid(pid, NULL, 0);
        return -1;
    }

    printf("CREATE driver %d\n", pid);
    return 0;
}

static int parse_positive_int(const char *text, int *value)
{
    char *end = NULL;
    errno = 0;

    long parsed = strtol(text, &end, 10);

    if (errno != 0 || end == text || *end != '\0' ||
        parsed <= 0 || parsed > INT_MAX)
        return -1;

    *value = (int)parsed;
    return 0;
}

static int no_more_arguments(char *extra)
{
    return extra == NULL;
}

static void print_help(void)
{
    printf("Команды:\n"
           "  create_driver\n"
           "  send_task <pid> <task_timer>\n"
           "  get_status <pid>\n"
           "  get_drivers\n"
           "  help\n"
           "  quit\n");
}

static void handle_command(char *line)
{
    char *command = strtok(line, " \t\r\n");

    if (command == NULL)
        return;

    if (strcmp(command, "create_driver") == 0) {
        if (!no_more_arguments(strtok(NULL, " \t\r\n"))) {
            printf("Использование: create_driver\n");
            return;
        }

        create_driver();
        return;
    }

    if (strcmp(command, "send_task") == 0) {
        char *pid_text = strtok(NULL, " \t\r\n");
        char *seconds_text = strtok(NULL, " \t\r\n");
        char *extra = strtok(NULL, " \t\r\n");

        int pid_value = 0;
        int seconds = 0;

        if (pid_text == NULL || seconds_text == NULL || extra != NULL ||
            parse_positive_int(pid_text, &pid_value) == -1 ||
            parse_positive_int(seconds_text, &seconds) == -1) {
            printf("Использование: send_task <pid> <task_timer>, "
                   "оба числа должны быть положительными\n");
            return;
        }

        driver_info *driver = find_driver((pid_t)pid_value);
        if (driver == NULL) {
            printf("Нет водителя с PID %d\n", pid_value);
            return;
        }

        send_message(driver->command_queue, MSG_TASK,
                     driver->pid, seconds, NORMAL_PRIORITY);
        return;
    }

    if (strcmp(command, "get_status") == 0) {
        char *pid_text = strtok(NULL, " \t\r\n");
        char *extra = strtok(NULL, " \t\r\n");

        int pid_value = 0;

        if (pid_text == NULL || extra != NULL ||
            parse_positive_int(pid_text, &pid_value) == -1) {
            printf("Использование: get_status <pid>\n");
            return;
        }

        driver_info *driver = find_driver((pid_t)pid_value);
        if (driver == NULL) {
            printf("Нет водителя с PID %d\n", pid_value);
            return;
        }

        send_message(driver->command_queue, MSG_STATUS_REQUEST,
                     driver->pid, 0, NORMAL_PRIORITY);
        return;
    }

    if (strcmp(command, "get_drivers") == 0) {
        if (!no_more_arguments(strtok(NULL, " \t\r\n"))) {
            printf("Использование: get_drivers\n");
            return;
        }

        if (driver_count == 0) {
            printf("Водители ещё не созданы\n");
            return;
        }

        printf("Запрошены статусы %zu водителей:\n", driver_count);

        for (size_t i = 0; i < driver_count; i++) {
            send_message(drivers[i].command_queue, MSG_STATUS_REQUEST,
                         drivers[i].pid, 0, NORMAL_PRIORITY);
        }

        return;
    }

    if (strcmp(command, "help") == 0) {
        print_help();
        return;
    }

    if (strcmp(command, "quit") == 0 ||
        strcmp(command, "exit") == 0) {
        stop_requested = 1;
        return;
    }

    printf("Неизвестная команда: %s\n", command);
    print_help();
}

static void handle_reply(void)
{
    taxi_message message;

    ssize_t size = mq_receive(reply_queue, (char *)&message,
                              sizeof(message), NULL);
    if (size == -1) {
        if (errno != EINTR)
            perror("CLI mq_receive");

        return;
    }

    if (size != sizeof(message)) {
        fprintf(stderr, "Ответ водителя имеет неправильный размер\n");
        return;
    }

    switch (message.type) {
    case MSG_STARTED:
        printf("Driver %d: задача запущена на %d с.\n",
               message.driver_pid, message.seconds);
        break;

    case MSG_BUSY:
        printf("Driver %d: Busy %d\n",
               message.driver_pid, message.seconds);
        break;

    case MSG_AVAILABLE:
        printf("Driver %d: Available\n", message.driver_pid);
        break;

    case MSG_FINISHED:
        printf("Driver %d: задача завершена, Available\n",
               message.driver_pid);
        break;

    default:
        printf("Неизвестный ответ от Driver %d\n",
               message.driver_pid);
        break;
    }
}

static void cleanup(void)
{
    // сначала просим все драйверы завершиться
    for (size_t i = 0; i < driver_count; i++) {
        send_message(drivers[i].command_queue, MSG_STOP,
                     drivers[i].pid, 0, STOP_PRIORITY);
    }

    // затем ждём каждого ребёнка, чтобы не оставить зомби
    for (size_t i = 0; i < driver_count; i++)
        waitpid(drivers[i].pid, NULL, 0);

    for (size_t i = 0; i < driver_count; i++) {
        char queue_name[QUEUE_NAME_SIZE];

        make_driver_queue_name(getpid(), drivers[i].pid,
                               queue_name, sizeof(queue_name));

        mq_close(drivers[i].command_queue);
        mq_unlink(queue_name);
    }

    if (reply_queue != (mqd_t)-1) {
        mq_close(reply_queue);
        mq_unlink(reply_queue_name);
    }

    free(drivers);
    drivers = NULL;
    driver_count = 0;
    driver_capacity = 0;
}

int main(void)
{
    // fgets не должен забирать из ядра несколько строк вперёд
    if (setvbuf(stdin, NULL, _IONBF, 0) != 0) {
        fprintf(stderr, "Не удалось настроить буферизацию stdin\n");
        return EXIT_FAILURE;
    }

    setup_signals();

    make_reply_queue_name(getpid(), reply_queue_name,
                          sizeof(reply_queue_name));

    reply_queue = create_queue(reply_queue_name);
    if (reply_queue == (mqd_t)-1) {
        perror("mq_open(replies)");
        return EXIT_FAILURE;
    }

    printf("CLI управления такси. PID CLI: %d\n", getpid());
    print_help();

    int interactive = isatty(STDIN_FILENO);
    int exit_status = EXIT_SUCCESS;

    while (!stop_requested) {
        if (interactive) {
            printf("taxi> ");
            fflush(stdout);
        }

        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(STDIN_FILENO, &read_fds);
        FD_SET(reply_queue, &read_fds);

        int max_fd =
            (STDIN_FILENO > reply_queue) ? STDIN_FILENO : reply_queue;

        int ready = select(max_fd + 1, &read_fds, NULL, NULL, NULL);
        if (ready == -1) {
            if (errno == EINTR)
                continue;

            perror("CLI select");
            exit_status = EXIT_FAILURE;
            break;
        }

        if (FD_ISSET(reply_queue, &read_fds))
            handle_reply();

        if (FD_ISSET(STDIN_FILENO, &read_fds)) {
            char line[INPUT_SIZE];

            if (fgets(line, sizeof(line), stdin) == NULL)
                break;              // ctrl+d штатное завершение CLI

            handle_command(line);
        }
    }

    printf("CLI завершает работу...\n");
    cleanup();

    return exit_status;
}