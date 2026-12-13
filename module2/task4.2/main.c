#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "priority_queue.h"

#define GENERATED_COUNT 10

static void print_message(const Message *message) {
    printf("Приоритет %3d: %s\n", message->priority, message->text);
}

static void print_queue(const PriorityQueue *queue) {
    const MessageNode *current = queue->head;
    int number = 1;

    if (current == NULL) {
        printf("Очередь пуста.\n");
        return;
    }

    printf("Текущая очередь (%d сообщений):\n", queue->size);
    while (current != NULL) {
        printf("%2d. ", number);
        print_message(&current->data);

        current = current->next;
        number++;
    }
}

static void report_removal(int found, const Message *message) {
    if (found) {
        printf("Извлечено сообщение. ");
        print_message(message);
    } else {
        printf("Подходящих сообщений в очереди нет.\n");
    }
}

int main(void) {
    PriorityQueue queue;
    Message removed;
    int found;

    queue_init(&queue);
    srand((unsigned int)time(NULL));

    printf("1. Генерация случайных сообщений\n");

    for (int i = 0; i < GENERATED_COUNT; i++) {
        Message message;

        message.priority = rand() % (MAX_PRIORITY + 1);
        snprintf(message.text, MESSAGE_TEXT_SIZE,
                 "Тестовое сообщение №%d", i + 1);

        if (queue_add(&queue, &message) != 0) {
            fprintf(stderr, "Не удалось добавить сообщение.\n");
            queue_clear(&queue);
            return 1;
        }

        printf("Добавлено. ");
        print_message(&message);
    }

    printf("\nОчередь после генерации\n");
    print_queue(&queue);

    printf("\n2. Извлечение первого сообщения\n");
    found = queue_pop_first(&queue, &removed);
    report_removal(found, &removed);

    if (queue.head != NULL) {
        int wanted_priority = queue.head->data.priority;

        printf("\n3. Извлечение с точным приоритетом %d\n",
               wanted_priority);
        found = queue_pop_priority(&queue, wanted_priority, &removed);
        report_removal(found, &removed);
    }

    if (queue.head != NULL) {
        int minimum_priority = queue.head->data.priority;

        printf("\n4. Извлечение с приоритетом не ниже %d\n",
               minimum_priority);
        found = queue_pop_min_priority(&queue, minimum_priority, &removed);
        report_removal(found, &removed);
    }

    printf("\n5. Поиск с заведомо недостижимым приоритетом 256\n");
    found = queue_pop_min_priority(&queue, 256, &removed);
    report_removal(found, &removed);

    printf("\nОчередь после всех извлечений\n");
    print_queue(&queue);

    queue_clear(&queue);
    return 0;
}
