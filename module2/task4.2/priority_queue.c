#include <stdlib.h>

#include "priority_queue.h"

void queue_init(PriorityQueue *queue) {
    queue->head = NULL;
    queue->size = 0;
}

int queue_add(PriorityQueue *queue, const Message *message) {
    MessageNode *previous = NULL;
    MessageNode *current;
    MessageNode *node;

    if (message == NULL || message->priority < MIN_PRIORITY ||
        message->priority > MAX_PRIORITY) {
        return -1;
    }

    node = malloc(sizeof(*node));
    if (node == NULL) {
        return -1;
    }

    node->data = *message;
    current = queue->head;

    
    // пропускаем сообщения с >= приоритетом (сообщения с = приоритетом сохраняют порядок)
    while (current != NULL && current->data.priority >= message->priority) {
        previous = current;
        current = current->next;
    }

    node->next = current;

    if (previous == NULL) {
        queue->head = node;
    } else {
        previous->next = node;
    }

    queue->size++;
    return 0;
}

// отсоединяет узел, возвращает данные и освобождает память
static int queue_remove_node(PriorityQueue *queue, MessageNode *previous,
                             MessageNode *node, Message *removed) {
    if (node == NULL) {
        return 0;
    }

    if (previous == NULL) {
        queue->head = node->next;
    } else {
        previous->next = node->next;
    }

    if (removed != NULL) {
        *removed = node->data;
    }

    free(node);
    queue->size--;
    return 1;
}

int queue_pop_first(PriorityQueue *queue, Message *removed) {
    return queue_remove_node(queue, NULL, queue->head, removed);
}

int queue_pop_priority(PriorityQueue *queue, int priority, Message *removed) {
    MessageNode *previous = NULL;
    MessageNode *current = queue->head;

    while (current != NULL) {
        if (current->data.priority == priority) {
            return queue_remove_node(queue, previous, current, removed);
        }

        previous = current;
        current = current->next;
    }

    return 0;
}

int queue_pop_min_priority(PriorityQueue *queue, int minimum_priority,
                           Message *removed) {
    MessageNode *previous = NULL;
    MessageNode *current = queue->head;

    while (current != NULL) {
        if (current->data.priority >= minimum_priority) {
            return queue_remove_node(queue, previous, current, removed);
        }

        previous = current;
        current = current->next;
    }

    return 0;
}

void queue_clear(PriorityQueue *queue) {
    MessageNode *current = queue->head;

    while (current != NULL) {
        MessageNode *next = current->next;
        free(current);
        current = next;
    }

    queue_init(queue);
}
