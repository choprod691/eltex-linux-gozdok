#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "permissions.h"

#define INPUT_SIZE 256

// читает строку целиком, удаляет символ новой строки
static int read_line(const char *prompt, char buffer[], size_t size) {
    printf("%s", prompt);

    if (fgets(buffer, (int)size, stdin) == NULL) {
        return 0;
    }

    if (strchr(buffer, '\n') == NULL) {
        int ch;

        // убирает остаток слишком длинной строки
        while ((ch = getchar()) != '\n' && ch != EOF) {
        }

        buffer[0] = '\0';
        printf("Ошибка: введена слишком длинная строка.\n");
        return 1;
    }

    buffer[strcspn(buffer, "\n")] = '\0';
    return 1;
}

// запрашивает число пока ввод не будет корректным
static int read_int(const char *prompt, int *value) {
    char buffer[INPUT_SIZE];
    char extra;

    while (read_line(prompt, buffer, sizeof(buffer))) {
        if (sscanf(buffer, " %d %c", value, &extra) == 1) {
            return 1;
        }

        printf("Ошибка: введите одно целое число.\n");
    }

    return 0;
}

// выводит маску во всех представлениях
static void print_mode(unsigned int mode) {
    char symbolic[PERMISSION_SYMBOLIC_SIZE];
    char binary[PERMISSION_BINARY_SIZE];

    permissions_to_symbolic(mode, symbolic);
    permissions_to_binary(mode, binary);

    printf("Буквенное представление: %s\n", symbolic);
    printf("Цифровое представление:  %03o\n", mode);
    printf("Битовое представление:   %s\n", binary);
}

int main(void) {
    unsigned int mode = 0;
    int choice;

    printf("Программа для работы с правами доступа.\n");
    printf("Изменения применяются только к текущей маске в памяти.\n");

    while (1) {
        printf("\nМеню:\n");
        printf("1. Ввести права вручную\n");
        printf("2. Получить права файла\n");
        printf("3. Изменить текущую маску\n");
        printf("4. Показать текущую маску\n");
        printf("0. Выход\n");

        if (!read_int("Выберите действие: ", &choice)) {
            printf("\nВвод завершён.\n");
            return 0;
        }

        if (choice == 0) {
            printf("Программа завершена.\n");
            return 0;
        }

        if (choice == 1) {
            char input[INPUT_SIZE];
            unsigned int new_mode;

            if (!read_line("Введите права (например, 755 или rwxr-xr-x): ",
                           input, sizeof(input))) {
                printf("\nВвод завершён.\n");
                return 0;
            }

            if (permissions_parse(input, &new_mode) != 0) {
                printf("Ошибка: используйте восьмеричное число до 0777\n");
                printf("или ровно девять символов вида rwxr-xr--.\n");
            } else {
                mode = new_mode;
                print_mode(mode);
            }
        } else if (choice == 2) {
            char path[INPUT_SIZE];
            unsigned int new_mode;

            if (!read_line("Введите имя файла: ", path, sizeof(path))) {
                printf("\nВвод завершён.\n");
                return 0;
            }

            if (permissions_from_file(path, &new_mode) != 0) {
                int error_code = errno;
                printf("Не удалось получить сведения о файле: %s\n",
                       strerror(error_code));
            } else {
                mode = new_mode;
                print_mode(mode);
            }
        } else if (choice == 3) {
            char command[INPUT_SIZE];

            printf("Примеры: u+x, g-w, a=r, ug+rw, u=rwx,g=rx,o=\n");
            if (!read_line("Введите команду изменения: ",
                           command, sizeof(command))) {
                printf("\nВвод завершён.\n");
                return 0;
            }

            if (permissions_modify(&mode, command) != 0) {
                printf("Ошибка: неверная команда. Текущая маска не изменена.\n");
            } else {
                print_mode(mode);
            }
        } else if (choice == 4) {
            print_mode(mode);
        } else {
            printf("Ошибка: такого пункта меню нет.\n");
        }
    }
}
