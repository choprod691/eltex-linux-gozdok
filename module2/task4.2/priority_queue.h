#ifndef PRIORITY_QUEUE_H
#define PRIORITY_QUEUE_H

#define MESSAGE_TEXT_SIZE 128
#define MIN_PRIORITY 0
#define MAX_PRIORITY 255

// сообщение и его приоритет
typedef struct {
    int priority;
    char text[MESSAGE_TEXT_SIZE];
} Message;

// узел односвязного списка сообщений
typedef struct MessageNode {
    Message data;
    struct MessageNode *next;
} MessageNode;

typedef struct {
    MessageNode *head;
    int size;
} PriorityQueue;

void queue_init(PriorityQueue *queue);

// добавляет сообщение на позицию по приоритету
int queue_add(PriorityQueue *queue, const Message *message);

// извлекает сообщение с высшим приоритетом
int queue_pop_first(PriorityQueue *queue, Message *removed);

// извлекает сообщение с указанным приоритетом
int queue_pop_priority(PriorityQueue *queue, int priority, Message *removed);

// извлекает сообщение с НЕ меньшим приоритом
int queue_pop_min_priority(PriorityQueue *queue, int minimum_priority,
                           Message *removed);

void queue_clear(PriorityQueue *queue);

#endif
