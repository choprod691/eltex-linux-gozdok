#include <errno.h>
#include <fcntl.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define SHM_SIZE 16384
#define MAX_NUMS 10
#define PRODUCE_PAUSE 1
#define CONSUME_PAUSE 1
#define SHM_NAME "/practice5_shm"   // объект появится в /dev/shm/practice5_shm
#define SEM_NAME "/practice5_sem"

// заголовок сегмента (состояние списка и генерации)
struct shm_header {
    long head;                // смещение первого блока (0 - список пуст)
    long tail;                // последний блок
    size_t used;              // занято байт
    int generation_done;      // 1 - производитель закончил генерацию
};

// count чисел + смещение следующего блока (count == 0 - обработан)
struct block {
    long next;                // 0 - последний блок
    int count;
    int data[];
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

// семафор POSIX

static void sem_lock(sem_t *sem)
{
    for (;;) {
        if (sem_wait(sem) == 0)
            return;
        if (errno == EINTR)
            continue;               // сигнал - повторим ожидание
        perror("sem_wait");
        exit(EXIT_FAILURE);
    }
}

static void sem_unlock(sem_t *sem)
{
    if (sem_post(sem) == -1)
        perror("sem_post");
}

// обход списка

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
    // O_EXCL один производитель, EEXIST - объект уже существует
    int fd = shm_open(SHM_NAME, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd == -1) {
        if (errno == EEXIST)
            fprintf(stderr, "Производитель уже запущен (объект %s существует).\n",
                    SHM_NAME);
        else
            perror("shm_open");
        exit(EXIT_FAILURE);
    }

    // новый объект имеет размер 0 - растягиваем до mmap
    if (ftruncate(fd, SHM_SIZE) == -1) {
        perror("ftruncate");
        close(fd);
        shm_unlink(SHM_NAME);
        exit(EXIT_FAILURE);
    }

    char *base = mmap(NULL, SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (base == MAP_FAILED) {
        perror("mmap");
        close(fd);
        shm_unlink(SHM_NAME);
        exit(EXIT_FAILURE);
    }
    close(fd);                      // дескриптор больше не нужен, mmap живёт сам

    sem_t *sem = sem_open(SEM_NAME, O_CREAT | O_EXCL, 0600, 1);
    if (sem == SEM_FAILED) {
        perror("sem_open");
        munmap(base, SHM_SIZE);
        shm_unlink(SHM_NAME);
        exit(EXIT_FAILURE);
    }

    struct shm_header *hdr = (void *)base;
    memset(hdr, 0, sizeof(*hdr));
    hdr->used = sizeof(*hdr);

    srand((unsigned)(time(NULL) ^ getpid()));
    printf("producer[%d]: сегмент %d байт. Генерация наборов...\n",
           getpid(), SHM_SIZE);

    int memory_full = 0;
    while (!stop_requested && !memory_full) {
        int count = 1 + rand() % MAX_NUMS;
        size_t need = sizeof(struct block) + (size_t)count * sizeof(int);
        long off = 0;

        sem_lock(sem);

        if (hdr->used + need > SHM_SIZE) {
            memory_full = 1;
        } else {
            off = (long)hdr->used;
            struct block *b = (void *)(base + off);
            b->next = 0;
            b->count = count;
            for (int i = 0; i < count; i++)
                b->data[i] = rand() % 1000;

            if (hdr->tail != 0)
                ((struct block *)(base + hdr->tail))->next = off;
            else
                hdr->head = off;
            hdr->tail = off;
            hdr->used += need;
        }
        sem_unlock(sem);

        if (!memory_full) {                 // печать и сон вне семафора
            printf("producer: блок по смещению %ld, %d чисел\n", off, count);
            sleep(PRODUCE_PAUSE);
        }
    }

    sem_lock(sem);
    hdr->generation_done = 1;
    sem_unlock(sem);
    printf("producer: генерация окончена, жду обработки всех наборов\n");

    while (!stop_requested) {
        sem_lock(sem);
        int done = all_processed(base);
        sem_unlock(sem);
        if (done)
            break;
        sleep(1);
    }

    sleep(1);   // даём потребителям завершиться

    if (munmap(base, SHM_SIZE) == -1)
        perror("munmap");
    if (sem_close(sem) == -1)
        perror("sem_close");

    // имена удаляет создатель, уже открытые дескрипторы продолжают работать
    if (shm_unlink(SHM_NAME) == -1)
        perror("shm_unlink");
    if (sem_unlink(SEM_NAME) == -1)
        perror("sem_unlink");
    printf("producer: память и семафор удалены, завершаюсь\n");
}

// потребитель

static void run_consumer(void)
{
    int fd = shm_open(SHM_NAME, O_RDWR, 0600);   /* без O_CREAT */
    if (fd == -1) {
        if (errno == ENOENT)
            fprintf(stderr, "Производитель не запущен (объекта %s нет).\n",
                    SHM_NAME);
        else
            perror("shm_open");
        exit(EXIT_FAILURE);
    }
    char *base = mmap(NULL, SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (base == MAP_FAILED) {
        perror("mmap");
        close(fd);
        exit(EXIT_FAILURE);
    }
    close(fd);

    sem_t *sem = sem_open(SEM_NAME, 0);          // существующий семафор
    if (sem == SEM_FAILED) {
        perror("sem_open");
        munmap(base, SHM_SIZE);
        exit(EXIT_FAILURE);
    }

    struct shm_header *hdr = (void *)base;
    printf("consumer[%d]: подключился, жду наборы\n", getpid());

    while (!stop_requested) {
        int numbers[MAX_NUMS];
        int taken = 0;
        int finished = 0;

        sem_lock(sem);

        for (long off = hdr->head; off != 0; ) {
            struct block *b = (void *)(base + off);
            if (b->count > 0) {
                taken = b->count;
                memcpy(numbers, b->data, (size_t)taken * sizeof(int));
                b->count = 0;
                break;
            }
            off = b->next;
        }
        if (taken == 0 && hdr->generation_done && all_processed(base))
            finished = 1;

        sem_unlock(sem);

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
        sleep(CONSUME_PAUSE);
    }

    if (munmap(base, SHM_SIZE) == -1)
        perror("munmap");
    if (sem_close(sem) == -1)
        perror("sem_close");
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