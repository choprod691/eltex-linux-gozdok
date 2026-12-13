#include <stdio.h>
#include <string.h>

#include "plugin_loader.h"

#define INPUT_SIZE 128

static int read_line(const char *prompt, char buffer[], size_t size) {
    printf("%s", prompt);

    if (fgets(buffer, (int)size, stdin) == NULL) {
        return 0;
    }

    if (strchr(buffer, '\n') == NULL) {
        int ch;
        while ((ch = getchar()) != '\n' && ch != EOF) {
        }
        buffer[0] = '\0';
    }

    buffer[strcspn(buffer, "\r\n")] = '\0';
    return 1;
}

static int read_int(const char *prompt, int min, int max, int *result) {
    char line[INPUT_SIZE];
    char extra;
    int value;

    while (read_line(prompt, line, sizeof(line))) {
        if (sscanf(line, " %d %c", &value, &extra) == 1 &&
            value >= min && value <= max) {
            *result = value;
            return 1;
        }

        printf("Введите целое число от %d до %d.\n", min, max);
    }

    return 0;
}

static int read_double(const char *prompt, double *result) {
    char line[INPUT_SIZE];
    char extra;
    double value;

    while (read_line(prompt, line, sizeof(line))) {
        if (sscanf(line, " %lf %c", &value, &extra) == 1) {
            *result = value;
            return 1;
        }

        printf("Введите вещественное число.\n");
    }

    return 0;
}

static void print_menu(const CommandRegistry *registry) {
    printf("\nДоступные операции:\n");

    for (size_t i = 0; i < registry->count; i++) {
        printf("%zu. %s\n", i + 1, registry->items[i].name);
    }

    printf("0. Выход\n");
}

int main(int argc, char *argv[]) {
    const char *plugin_directory = argc == 2 ? argv[1] : "plugins";
    CommandRegistry registry;
    int choice;

    if (argc > 2) {
        fprintf(stderr, "Использование: %s [каталог_с_библиотеками]\n", argv[0]);
        return 1;
    }

    registry_init(&registry);

    if (registry_load(&registry, plugin_directory) != 0) {
        registry_clear(&registry);
        return 1;
    }

    while (1) {
        double a;
        double b;
        double result;
        Command *command;

        print_menu(&registry);

        if (!read_int("Выберите операцию: ", 0, (int)registry.count, &choice)) {
            break;
        }

        if (choice == 0) {
            break;
        }

        command = &registry.items[choice - 1];

        if (!read_double("Первый аргумент: ", &a) ||
            !read_double("Второй аргумент: ", &b)) {
            break;
        }

        if (command->operation(a, b, &result) == 0) {
            printf("Результат: %.10g\n", result);
        } else {
            printf("Операция %s не может быть выполнена с такими аргументами.\n",
                   command->name);
        }
    }

    registry_clear(&registry);
    printf("Программа завершена.\n");
    return 0;
}
