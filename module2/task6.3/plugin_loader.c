#include <dirent.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "plugin_loader.h"

#define PATH_SIZE 4096

void registry_init(CommandRegistry *registry) {
    registry->items = NULL;
    registry->count = 0;
}

static int has_library_extension(const char *name) {
    size_t length = strlen(name);
    return length > 3 && strcmp(name + length - 3, ".so") == 0;
}

static int registry_append(CommandRegistry *registry, const char *name,
                           size_t name_length, void *handle,
                           BinaryOperation operation) {
    Command *new_items = realloc(registry->items,
                                 (registry->count + 1) * sizeof(*new_items));

    if (new_items == NULL) {
        return -1;
    }

    registry->items = new_items;

    Command *command = &registry->items[registry->count];
    memcpy(command->name, name, name_length);
    command->name[name_length] = '\0';
    command->handle = handle;
    command->operation = operation;

    registry->count++;
    return 0;
}

static int compare_commands(const void *first, const void *second) {
    const Command *first_command = first;
    const Command *second_command = second;
    return strcmp(first_command->name, second_command->name);
}

int registry_load(CommandRegistry *registry, const char *directory_path) {
    DIR *directory = opendir(directory_path);
    struct dirent *entry;

    if (directory == NULL) {
        fprintf(stderr, "Не удалось открыть каталог: %s\n", directory_path);
        return -1;
    }

    while ((entry = readdir(directory)) != NULL) {
        const char *file_name = entry->d_name;
        size_t file_length = strlen(file_name);
        size_t command_length;
        char library_path[PATH_SIZE];
        int path_length;
        void *handle;
        void *symbol;
        const char *error;
        BinaryOperation operation = NULL;

        if (!has_library_extension(file_name)) {
            continue;
        }

        command_length = file_length - 3;
        if (command_length == 0 || command_length >= COMMAND_NAME_SIZE) {
            fprintf(stderr, "Пропущен файл со слишком длинным именем: %s\n",
                    file_name);
            continue;
        }

        path_length = snprintf(library_path, sizeof(library_path), "%s/%s",
                               directory_path, file_name);
        if (path_length < 0 || (size_t)path_length >= sizeof(library_path)) {
            fprintf(stderr, "Пропущен файл: путь слишком длинный.\n");
            continue;
        }

        handle = dlopen(library_path, RTLD_NOW | RTLD_LOCAL);
        if (handle == NULL) {
            fprintf(stderr, "Не удалось загрузить %s: %s\n",
                    library_path, dlerror());
            continue;
        }

        dlerror(); // удаляем старое сообщение об ошибке
        symbol = dlsym(handle, OPERATION_SYMBOL);
        error = dlerror();

        if (error != NULL) {
            fprintf(stderr, "В %s нет функции %s: %s\n",
                    library_path, OPERATION_SYMBOL, error);
            dlclose(handle);
            continue;
        }

        _Static_assert(sizeof(operation) == sizeof(symbol),
                       "Размеры указателей должны совпадать");
        memcpy(&operation, &symbol, sizeof(operation));

        if (registry_append(registry, file_name, command_length,
                            handle, operation) != 0) {
            fprintf(stderr, "Недостаточно памяти для команды %s.\n", file_name);
            dlclose(handle);
            continue;
        }

        printf("Загружена команда: %.*s\n",
               (int)command_length, file_name);
    }

    closedir(directory);

    if (registry->count > 1) {
        qsort(registry->items, registry->count,
              sizeof(*registry->items), compare_commands);
    }

    if (registry->count == 0) {
        fprintf(stderr, "В каталоге нет подходящих библиотек.\n");
        return -1;
    }

    return 0;
}

void registry_clear(CommandRegistry *registry) {
    for (size_t i = 0; i < registry->count; i++) {
        dlclose(registry->items[i].handle);
    }

    free(registry->items);
    registry_init(registry);
}
