#include <arpa/inet.h>
#include <errno.h>
#include <netinet/if_ether.h>   // ETH_P_IP
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

#define PACKET_BUF 2048
#define PREVIEW_LEN 24          // сколько байт полезной нагрузки показать

// одна запись о перехваченном пакете (уже в текстовом виде)
struct record {
    double time_sec;            // время от начала захвата
    char src_mac[18], dst_mac[18];
    char src_ip[16], dst_ip[16];
    unsigned src_port, dst_port;
    char preview[PREVIEW_LEN + 1];
};

static struct record *records = NULL;
static size_t record_count = 0, record_cap = 0;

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
    sa.sa_flags = 0;            // без SA_RESTART, recvfrom прервётся
    if (sigaction(SIGINT, &sa, NULL) == -1) {
        perror("sigaction");
        exit(EXIT_FAILURE);
    }
}

static void mac_to_str(const unsigned char *m, char *out)
{
    snprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x",
             m[0], m[1], m[2], m[3], m[4], m[5]);
}

// сохранить запись (динамический массив с удвоением)
static void save_record(const struct record *rec)
{
    if (record_count == record_cap) {
        size_t new_cap = (record_cap == 0) ? 64 : record_cap * 2;
        struct record *bigger = realloc(records, new_cap * sizeof(*records));
        if (bigger == NULL) {
            perror("realloc");
            exit(EXIT_FAILURE);
        }
        records = bigger;
        record_cap = new_cap;
    }
    records[record_count++] = *rec;
}

// возвращает 1, если это UDP и порт подходит под фильтр
static int parse_packet(const unsigned char *buf, ssize_t n,
                        unsigned filter_port, struct record *rec)
{
    if (n < 14 + 20 + 8)
        return 0;   // слишком короткий

    // ethernet
    unsigned ethertype = ((unsigned)buf[12] << 8) | buf[13];
    if (ethertype != 0x0800)
        return 0;   // не ipv4

    mac_to_str(buf, rec->dst_mac);
    mac_to_str(buf + 6, rec->src_mac);

    // ip
    const unsigned char *ip = buf + 14;
    unsigned ihl = (unsigned)(ip[0] & 0x0f) * 4;  // длина ip-заголовка в байтах
    if (ihl < 20 || n < 14 + (ssize_t)ihl + 8)
        return 0;
    if (ip[9] != 17)
        return 0;   // не UDP

    inet_ntop(AF_INET, ip + 12, rec->src_ip, sizeof(rec->src_ip));
    inet_ntop(AF_INET, ip + 16, rec->dst_ip, sizeof(rec->dst_ip));

    // UDP
    const unsigned char *udp = ip + ihl;
    rec->src_port = ((unsigned)udp[0] << 8) | udp[1];
    rec->dst_port = ((unsigned)udp[2] << 8) | udp[3];
    unsigned udp_len = ((unsigned)udp[4] << 8) | udp[5];

    if (filter_port != 0 &&
        rec->src_port != filter_port && rec->dst_port != filter_port)
        return 0;                                 // не подходит под фильтр

    // просмотр полезной нагрузки
    const unsigned char *data = udp + 8;
    ssize_t data_len = (udp_len > 8) ? (ssize_t)udp_len - 8 : 0;
    ssize_t available = n - (data - buf);         // пришедшие байты
    if (data_len > available)
        data_len = available;
    if (data_len < 0)
        data_len = 0;

    size_t show = (size_t)(data_len < PREVIEW_LEN ? data_len : PREVIEW_LEN);
    for (size_t i = 0; i < show; i++) {
        unsigned char c = data[i];
        rec->preview[i] = (c >= 32 && c <= 126) ? (char)c : '.';
    }
    rec->preview[show] = '\0';
    return 1;
}

int main(int argc, char **argv)
{
    if (argc < 2 || argc > 3) {
        fprintf(stderr,
                "Использование: sudo %s <chat|dns|all> [файл_отчёта]\n"
                "  chat — сообщения чата из задания 6 (порт 7777)\n"
                "  dns  — DNS-трафик (порт 53)\n"
                "  all  — все UDP-пакеты\n", argv[0]);
        return EXIT_FAILURE;
    }

    unsigned filter_port;
    const char *filter_name = argv[1];
    if (strcmp(filter_name, "chat") == 0) {
        filter_port = 7777;
    } else if (strcmp(filter_name, "dns") == 0) {
        filter_port = 53;
    } else if (strcmp(filter_name, "all") == 0) {
        filter_port = 0;                          // 0 = без фильтра
    } else {
        fprintf(stderr, "Неизвестный фильтр: %s\n", filter_name);
        return EXIT_FAILURE;
    }
    const char *out_path = (argc == 3) ? argv[2] : "capture.txt";

    setup_sigint();

    // сокет канального уровня
    int sock = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_IP));
    if (sock == -1) {
        if (errno == EPERM)
            fprintf(stderr, "Нужны права root: запустите через sudo\n");
        else
            perror("socket(AF_PACKET)");
        return EXIT_FAILURE;
    }

    struct timeval start;
    gettimeofday(&start, NULL);
    printf("Захват начат (фильтр: %s). Ctrl+C для завершения.\n", filter_name);

    while (!stop_requested) {
        unsigned char buf[PACKET_BUF];
        ssize_t n = recvfrom(sock, buf, sizeof(buf), 0, NULL, NULL);
        if (n == -1) {
            if (errno == EINTR)
                continue;   // сигнал - проверяем флаг
            perror("recvfrom");
            break;
        }

        struct record rec;
        if (!parse_packet(buf, n, filter_port, &rec))
            continue;   // не наш пакет

        struct timeval now;
        gettimeofday(&now, NULL);
        rec.time_sec = (double)(now.tv_sec - start.tv_sec) +
                       (double)(now.tv_usec - start.tv_usec) / 1000000.0;
        save_record(&rec);
    }

    close(sock);

    // вывод результатов
    FILE *out = fopen(out_path, "w");
    if (out == NULL)
        perror("fopen (отчёт будет только на экране)");

    printf("\nЗахват окончен: %zu UDP-пакетов\n", record_count);
    if (out != NULL)
        fprintf(out, "Захват (%s): %zu UDP-пакетов\n", filter_name, record_count);

    for (size_t i = 0; i < record_count; i++) {
        const struct record *r = &records[i];
        char line[512];
        int len = snprintf(line, sizeof(line),
            "#%-3zu %8.3f s  %s  %s:%u -> %s:%u  MAC %s -> %s  %s",
            i + 1, r->time_sec, "",
            r->src_ip, r->src_port, r->dst_ip, r->dst_port,
            r->src_mac, r->dst_mac, r->preview);
        (void)len;
        printf("%s\n", line);
        if (out != NULL)
            fprintf(out, "%s\n", line);
    }

    if (out != NULL) {
        fclose(out);
        printf("Отчёт сохранён в %s\n", out_path);
    }
    free(records);
    return EXIT_SUCCESS;
}