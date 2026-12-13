#include <ctype.h>
#include <string.h>
#include <sys/stat.h>

#include "permissions.h"

// маски (владелец, группа, пользователи)
static const unsigned int permission_masks[9] = {
    0400, 0200, 0100,
    0040, 0020, 0010,
    0004, 0002, 0001
};

// разбор восьмеричной записи
static int permissions_from_octal(const char *text, unsigned int *mode) {
    unsigned int result = 0;

    if (text[0] == '\0') {
        return -1;
    }

    for (const char *p = text; *p != '\0'; p++) {
        if (*p < '0' || *p > '7') {
            return -1;
        }

        result = result * 8 + (unsigned int)(*p - '0');

        if (result > 0777) {
            return -1;
        }
    }

    *mode = result;
    return 0;
}

// разбирает буквенную запись прав
static int permissions_from_symbolic(const char *text, unsigned int *mode) {
    const char letters[9] = {'r', 'w', 'x', 'r', 'w', 'x', 'r', 'w', 'x'};
    unsigned int result = 0;

    if (strlen(text) != 9) {
        return -1;
    }

    for (int i = 0; i < 9; i++) {
        if (text[i] == letters[i]) {
            result |= permission_masks[i];
        } else if (text[i] != '-') {
            return -1;
        }
    }

    *mode = result;
    return 0;
}

int permissions_parse(const char *text, unsigned int *mode) {
    // символы для отличий буквенной записи
    if (strpbrk(text, "rwx-") != NULL) {
        return permissions_from_symbolic(text, mode);
    }

    return permissions_from_octal(text, mode);
}

int permissions_from_file(const char *path, unsigned int *mode) {
    struct stat info;

    if (stat(path, &info) != 0) {
        return -1;
    }

    // rwx, без типа файла
    *mode = (unsigned int)(info.st_mode & 0777);
    return 0;
}

void permissions_to_symbolic(unsigned int mode, char output[]) {
    const char letters[9] = {'r', 'w', 'x', 'r', 'w', 'x', 'r', 'w', 'x'};

    for (int i = 0; i < 9; i++) {
        output[i] = (mode & permission_masks[i]) ? letters[i] : '-';
    }

    output[9] = '\0';
}

void permissions_to_binary(unsigned int mode, char output[]) {
    int position = 0;

    for (int i = 0; i < 9; i++) {
        output[position++] = (mode & permission_masks[i]) ? '1' : '0';

        // разделяет владельца, группу и пользователей
        if (i == 2 || i == 5) {
            output[position++] = ' ';
        }
    }

    output[position] = '\0';
}

static void skip_spaces(const char **position) {
    while (isspace((unsigned char)**position)) {
        (*position)++;
    }
}


// применяет команды, разделённые запятыми (изменения в mode)
int permissions_modify(unsigned int *mode, const char *command) {
    const char *p = command;
    unsigned int result = *mode;

    skip_spaces(&p);
    if (*p == '\0') {
        return -1;
    }

    while (*p != '\0') {
        unsigned int who = 0;
        unsigned int permissions = 0;
        unsigned int mask = 0;
        char operation;

        // определяем, чьи права меняются (u, g, o или a)
        while (*p == 'u' || *p == 'g' || *p == 'o' || *p == 'a') {
            if (*p == 'u') {
                who |= 0700;
            } else if (*p == 'g') {
                who |= 0070;
            } else if (*p == 'o') {
                who |= 0007;
            } else {
                who |= 0777;
            }
            p++;
        }

        // без указанной категории - команда применяется ко всем
        if (who == 0) {
            who = 0777;
        }

        skip_spaces(&p);

        // читает операцию
        operation = *p;
        if (operation != '+' && operation != '-' && operation != '=') {
            return -1;
        }
        p++;

        skip_spaces(&p);

        // собирает права rwx в одну маску
        while (*p == 'r' || *p == 'w' || *p == 'x') {
            if (*p == 'r') {
                permissions |= 4;
            } else if (*p == 'w') {
                permissions |= 2;
            } else {
                permissions |= 1;
            }
            p++;
        }

        // копирует rwx в выбранные категории
        if (who & 0700) {
            mask |= permissions << 6;
        }
        if (who & 0070) {
            mask |= permissions << 3;
        }
        if (who & 0007) {
            mask |= permissions;
        }

        // изменяет маску
        if (operation == '+') {
            result |= mask;
        } else if (operation == '-') {
            result &= ~mask;
        } else {
            result = (result & ~who) | mask;
        }

        skip_spaces(&p);

        if (*p == '\0') {
            break;
        }

        // команда начинается после запятой
        if (*p != ',') {
            return -1;
        }
        p++;
        skip_spaces(&p);

        if (*p == '\0') {
            return -1;
        }
    }

    *mode = result;
    return 0;
}
