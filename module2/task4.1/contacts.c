#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "contacts.h"

int values_add(ValueList *list, const char *value) {
    if (list->count >= MAX_VALUES) {
        return -1;
    }

    snprintf(list->items[list->count], TEXT_LEN, "%s", value);
    list->count++;
    return 0;
}

void values_clear(ValueList *list) {
    list->count = 0;
}

void contact_init(Contact *contact) {
    memset(contact, 0, sizeof(*contact));
}

void book_init(PhoneBook *book) {
    book->head = NULL;
    book->tail = NULL;
    book->count = 0;
}

// определяет порядок (фамилия, имя и отчество)
static int contact_compare(const Contact *first, const Contact *second) {
    int result = strcmp(first->last_name, second->last_name);

    if (result != 0) {
        return result;
    }

    result = strcmp(first->first_name, second->first_name);
    if (result != 0) {
        return result;
    }

    return strcmp(first->middle_name, second->middle_name);
}

// вставляет выделенный узел на место заданное сортировкой
static void book_insert_node(PhoneBook *book, ContactNode *node,
                             const Contact *contact) {
    ContactNode *current = book->head;

    node->data = *contact;
    node->prev = NULL;
    node->next = NULL;

    // ищет первый контакт, который идёт после нового
    while (current != NULL && contact_compare(contact, &current->data) > 0) {
        current = current->next;
    }

    if (current == NULL) {
        // достигли конца (новый узел становится последним)
        node->prev = book->tail;

        if (book->tail != NULL) {
            book->tail->next = node;
        } else {
            book->head = node;
        }

        book->tail = node;
    } else {
        // вставляет новый узел перед текущим
        node->next = current;
        node->prev = current->prev;

        if (current->prev != NULL) {
            current->prev->next = node;
        } else {
            book->head = node;
        }

        current->prev = node;
    }

    book->count++;
}

// отсоединяет узел от списка (но без освобождения памяти)
static void book_unlink_node(PhoneBook *book, ContactNode *node) {
    if (node->prev != NULL) {
        node->prev->next = node->next;
    } else {
        book->head = node->next;
    }

    if (node->next != NULL) {
        node->next->prev = node->prev;
    } else {
        book->tail = node->prev;
    }

    book->count--;
}

ContactNode *book_add(PhoneBook *book, const Contact *contact) {
    ContactNode *node = malloc(sizeof(*node));

    if (node == NULL) {
        return NULL;
    }

    book_insert_node(book, node, contact);
    return node;
}

ContactNode *book_get(PhoneBook *book, int index) {
    ContactNode *current;

    if (index < 0 || index >= book->count) {
        return NULL;
    }

    current = book->head;
    for (int i = 0; i < index; i++) {
        current = current->next;
    }

    return current;
}

void book_update(PhoneBook *book, ContactNode *node, const Contact *contact) {
    // после изменения фамилии или имени может быть другая позиция
    book_unlink_node(book, node);
    book_insert_node(book, node, contact);
}

void book_remove(PhoneBook *book, ContactNode *node) {
    if (node == NULL) {
        return;
    }

    book_unlink_node(book, node);
    free(node);
}

void book_clear(PhoneBook *book) {
    ContactNode *current = book->head;

    while (current != NULL) {
        ContactNode *next = current->next;
        free(current);
        current = next;
    }

    book_init(book);
}
