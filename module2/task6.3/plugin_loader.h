#ifndef PLUGIN_LOADER_H
#define PLUGIN_LOADER_H

#include <stddef.h>

#include "operation.h"

#define COMMAND_NAME_SIZE 64

typedef struct {
    char name[COMMAND_NAME_SIZE];
    void *handle;
    BinaryOperation operation;
} Command;

typedef struct {
    Command *items;
    size_t count;
} CommandRegistry;

void registry_init(CommandRegistry *registry);
int registry_load(CommandRegistry *registry, const char *directory);
void registry_clear(CommandRegistry *registry);

#endif
