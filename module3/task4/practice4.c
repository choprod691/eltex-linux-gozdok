#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define SHM_SIZE 16384        // размер сегмента разделяемой памяти (байт)
#define MAX_NUMS 10           // max чисел в одном наборе
#define PRODUCE_PAUSE 1       // пауза производителя между наборами (сек)
#define CONSUME_PAUSE 1       // пауза потребителя между наборами (сек)
#define KEY_FILE "/tmp/practice4_sysv.key"
#define PROJ_SHM 'S'          // ftok для памяти
#define PROJ_SEM 'T'          // ftok для семафора

// Заголовок сегмента: состояние списка и генерации
struct shm_header {
    long head;                // смещение первого блока (0 - список пуст)
    long tail;                // последний блок (в него пишем next нового)
    size_t used;              // сколько байт сегмента уже занято
    int generation_done;      // 1 - производитель закончил генерацию
};

// "count" чисел + смещение следующего блока (0 - набор обработан)
struct block {
    long next;                // смещение следующего блока (0 = последний)
    int count;
    int data[];               // гибкий массив count чисел за заголовком
};

union semun {
    int val;
    struct semid_ds *buf;
    unsigned short *array;
};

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

// общие ключи

static key_t make_key(char proj_id)
{
    int fd = open(KEY_FILE, O_RDWR | O_CREAT, 0600);
    if (fd == -1) {
        perror("open key file");
        exit(EXIT_FAILURE);
    }
    close(fd);

    key_t key = ftok(KEY_FILE, proj_id);
    if (key == (key_t)-1) {
        perror("ftok");
        exit(EXIT_FAILURE);
    }
    return key;
}

// семафор P (захват) и V (освобождение)

static int sem_lock(int semid)
{
    struct sembuf op = {0, -1, SEM_UNDO};   // семафор 0, операция -1
    for (;;) {
        if (semop(semid, &op, 1) == 0)
            return 0;
        if (errno == EINTR)
            continue;                        // сигнал - повторим
        if (errno == EIDRM || errno == EINVAL)
            return -1;                       // семафор удалили - пора выходить
        perror("semop lock");
        exit(EXIT_FAILURE);
    }
}

static void sem_unlock(int semid)
{
    struct sembuf op = {0, 1, SEM_UNDO};    // операция +1
    if (semop(semid, &op, 1) == -1 && errno != EIDRM && errno != EINVAL)
        perror("semop unlock");
}

// обход списка

// 1, если во всех блоках count - 0 (всё обработано)
static int all_processed(const char *base)
{
    const struct shm_header *hdr = (const void *)base;
    for (long off = hdr->head; off != 0; ) {
        const struct block *b = (const void *)(base + off);
        if (b->count > 0)
            return 0;
        off = b->next;
    }
    return 1;
}

// производитель

static void run_producer(void)
{
    // создаём сегмент и семафор: IPC_EXCL = один производитель
    int shmid = shmget(make_key(PROJ_SHM), SHM_SIZE, IPC_CREAT | IPC_EXCL | 0600);
    if (shmid == -1) {
        if (errno == EEXIST)
            fprintf(stderr, "Производитель уже запущен (сегмент существует).\n");
        else
            perror("shmget");
        exit(EXIT_FAILURE);
    }

    int semid = semget(make_key(PROJ_SEM), 1, IPC_CREAT | IPC_EXCL | 0600);
    if (semid == -1) {
        perror("semget");
        shmctl(shmid, IPC_RMID, NULL);       // убираем то, что успели создать
        exit(EXIT_FAILURE);
    }

    union semun init;
    init.val = 1;                            // двоичный семафор - ресурс свободен
    if (semctl(semid, 0, SETVAL, init) == -1) {
        perror("semctl SETVAL");
        shmctl(shmid, IPC_RMID, NULL);
        semctl(semid, 0, IPC_RMID);
        exit(EXIT_FAILURE);
    }

    char *base = shmat(shmid, NULL, 0);      // подключаем сегмент
    if (base == (void *)-1) {
        perror("shmat");
        shmctl(shmid, IPC_RMID, NULL);
        semctl(semid, 0, IPC_RMID);
        exit(EXIT_FAILURE);
    }
    struct shm_header *hdr = (void *)base;
    memset(hdr, 0, sizeof(*hdr));            // head=tail=0, used=0, done=0
    hdr->used = sizeof(*hdr);                // блоки - сразу после заголовка

    srand((unsigned)(time(NULL) ^ getpid()));
    printf("producer[%d]: сегмент %d байт. Генерация наборов...\n",
           getpid(), SHM_SIZE);

    int memory_full = 0;
    while (!stop_requested && !memory_full) {
        int count = 1 + rand() % MAX_NUMS;   // случайное количество (1..10)
        size_t need = sizeof(struct block) + (size_t)count * sizeof(int);
        long off = 0;

        if (sem_lock(semid) == -1)
            break;

        if (hdr->used + need > SHM_SIZE) {
            memory_full = 1;                 // память исчерпана - стоп генерация
        } else {
            off = (long)hdr->used;           // новый блок - в конец занятой области
            struct block *b = (void *)(base + off);
            b->next = 0;                     // пока он последний
            b->count = count;
            for (int i = 0; i < count; i++)
                b->data[i] = rand() % 1000;

            // присоединяем блок к концу списка
            if (hdr->tail != 0)
                ((struct block *)(base + hdr->tail))->next = off;
            else
                hdr->head = off;             // первый блок в списке
            hdr->tail = off;
            hdr->used += need;
        }
        sem_unlock(semid);

        if (!memory_full) {                  // печать и сон вне семафора
            printf("producer: блок по смещению %ld, %d чисел\n", off, count);
            sleep(PRODUCE_PAUSE);
        }
    }

    // генерация окончена (сообщаем потребителям)
    if (sem_lock(semid) == 0) {
        hdr->generation_done = 1;
        sem_unlock(semid);
    }
    printf("producer: генерация окончена, жду обработки всех наборов\n");

    // периодически проверяем, всё ли обработано (сон между проверками)
    while (!stop_requested) {
        if (sem_lock(semid) == -1)
            break;
        int done = all_processed(base);
        sem_unlock(semid);
        if (done)
            break;
        sleep(1);
    }

    sleep(1);   // даём потребителям отключиться

    if (shmdt(base) == -1)
        perror("shmdt");
    if (shmctl(shmid, IPC_RMID, NULL) == -1)
        perror("shmctl IPC_RMID");
    if (semctl(semid, 0, IPC_RMID) == -1)
        perror("semctl IPC_RMID");
    printf("producer: память и семафор удалены, завершаюсь\n");
}

// потребитель

static void run_consumer(void)
{
    // подключаемся к СУЩЕСТВУЮЩИМ объектам (без IPC_CREAT)
    int shmid = shmget(make_key(PROJ_SHM), SHM_SIZE, 0600);
    if (shmid == -1) {
        if (errno == ENOENT)
            fprintf(stderr, "Производитель не запущен (сегмента нет).\n");
        else
            perror("shmget");
        exit(EXIT_FAILURE);
    }
    int semid = semget(make_key(PROJ_SEM), 1, 0600);
    if (semid == -1) {
        perror("semget");
        exit(EXIT_FAILURE);
    }
    char *base = shmat(shmid, NULL, 0);
    if (base == (void *)-1) {
        perror("shmat");
        exit(EXIT_FAILURE);
    }
    struct shm_header *hdr = (void *)base;
    printf("consumer[%d]: подключился, жду наборы\n", getpid());

    while (!stop_requested) {
        int numbers[MAX_NUMS];
        int taken = 0;
        int finished = 0;

        if (sem_lock(semid) == -1)
            break;                           // семафор удалён производителем

        // взять 1 необработанный набор
        for (long off = hdr->head; off != 0; ) {
            struct block *b = (void *)(base + off);
            if (b->count > 0) {
                taken = b->count;
                memcpy(numbers, b->data, (size_t)taken * sizeof(int));
                b->count = 0;                // пометили как обработанный
                break;
            }
            off = b->next;
        }
        if (taken == 0 && hdr->generation_done && all_processed(base))
            finished = 1;

        sem_unlock(semid);

        // анализ и печать, вне семафора, по локальной копии
        if (taken > 0) {
            int mn = numbers[0], mx = numbers[0];
            for (int i = 1; i < taken; i++) {
                if (numbers[i] < mn) mn = numbers[i];
                if (numbers[i] > mx) mx = numbers[i];
            }
            printf("consumer[%d]: набор из %d чисел: min=%d, max=%d\n",
                   getpid(), taken, mn, mx);
        }
        if (finished)
            break;
        sleep(CONSUME_PAUSE);                // периодическое чтение
    }

    if (shmdt(base) == -1)
        perror("shmdt");
    printf("consumer[%d]: завершаюсь\n", getpid());
}

// мейн

int main(int argc, char **argv)
{
    setup_sigint();

    if (argc == 2 && strcmp(argv[1], "-p") == 0) {
        run_producer();
    } else if (argc == 2 && strcmp(argv[1], "-c") == 0) {
        run_consumer();
    } else {
        fprintf(stderr,
                "Использование:\n"
                "  %s -p   производитель (один)\n"
                "  %s -c   потребитель (можно несколько)\n", argv[0], argv[0]);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}