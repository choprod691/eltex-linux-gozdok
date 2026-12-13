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
    book->root = NULL;
    book->count = 0;
    book->changes_since_balance = 0;
}

// порядок - фамилия, имя, отчество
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

static ContactNode *node_create(const Contact *contact) {
    ContactNode *node = malloc(sizeof(*node));

    if (node == NULL) {
        return NULL;
    }

    node->data = *contact;
    node->left = NULL;
    node->right = NULL;
    return node;
}

// вставляет узел по правилам бинарного дерева поиска
static void book_insert_node(PhoneBook *book, ContactNode *node) {
    ContactNode **link = &book->root;

    while (*link != NULL) {
        if (contact_compare(&node->data, &(*link)->data) < 0) {
            link = &(*link)->left;
        } else {
            link = &(*link)->right;
        }
    }

    *link = node;
    book->count++;
}

// находит указатель, который ведёт к узлу
static ContactNode **book_find_node_link(ContactNode **link,
                                         const ContactNode *target) {
    ContactNode **found;

    if (*link == NULL) {
        return NULL;
    }

    if (*link == target) {
        return link;
    }

    found = book_find_node_link(&(*link)->left, target);
    if (found != NULL) {
        return found;
    }

    return book_find_node_link(&(*link)->right, target);
}

// удаляет узел без балансировки
static int book_delete_node(PhoneBook *book, ContactNode *node) {
    ContactNode **link = book_find_node_link(&book->root, node);

    if (link == NULL) {
        return -1;
    }

    if (node->left == NULL) {
        *link = node->right;
        free(node);
    } else if (node->right == NULL) {
        *link = node->left;
        free(node);
    } else {
        ContactNode **successor_link = &node->right;
        ContactNode *successor;

        // следующий контакт - самый левый в правом поддреве
        while ((*successor_link)->left != NULL) {
            successor_link = &(*successor_link)->left;
        }

        successor = *successor_link;
        node->data = successor->data;
        *successor_link = successor->right;
        free(successor);
    }

    book->count--;
    return 0;
}

// центрированный обход - левое поддрево, узел, правое поддерево
static ContactNode *node_at_inorder(ContactNode *node, int *remaining) {
    ContactNode *found;

    if (node == NULL) {
        return NULL;
    }

    found = node_at_inorder(node->left, remaining);
    if (found != NULL) {
        return found;
    }

    if (*remaining == 0) {
        return node;
    }
    (*remaining)--;

    return node_at_inorder(node->right, remaining);
}

ContactNode *book_get(PhoneBook *book, int index) {
    int remaining;

    if (index < 0 || index >= book->count) {
        return NULL;
    }

    remaining = index;
    return node_at_inorder(book->root, &remaining);
}

// сохраняет узлы в массив в отсортированном виде
static void collect_nodes_inorder(ContactNode *node, ContactNode *nodes[],
                                  int *index) {
    if (node == NULL) {
        return;
    }

    collect_nodes_inorder(node->left, nodes, index);
    nodes[*index] = node;
    (*index)++;
    collect_nodes_inorder(node->right, nodes, index);
}

// строит min по высоте дерево из сортированного массива
static ContactNode *build_balanced_tree(ContactNode *nodes[],
                                        int left, int right) {
    int middle;
    ContactNode *node;

    if (left > right) {
        return NULL;
    }

    middle = left + (right - left) / 2;
    node = nodes[middle];

    node->left = build_balanced_tree(nodes, left, middle - 1);
    node->right = build_balanced_tree(nodes, middle + 1, right);
    return node;
}

int book_rebalance(PhoneBook *book) {
    ContactNode **nodes;
    int index = 0;

    if (book->count < 2) {
        book->changes_since_balance = 0;
        return 0;
    }

    nodes = malloc((size_t)book->count * sizeof(*nodes));
    if (nodes == NULL) {
        return -1;
    }

    collect_nodes_inorder(book->root, nodes, &index);
    book->root = build_balanced_tree(nodes, 0, book->count - 1);

    free(nodes);
    book->changes_since_balance = 0;
    return 0;
}

// запускает балансировку после каждых 5-и изменений
static void book_after_change(PhoneBook *book) {
    book->changes_since_balance++;

    if (book->changes_since_balance >= BALANCE_INTERVAL) {
        // памяти мало - дерево остаётся корректным (но и без балансировки)
        (void)book_rebalance(book);
    }
}

int book_add(PhoneBook *book, const Contact *contact) {
    ContactNode *node = node_create(contact);

    if (node == NULL) {
        return -1;
    }

    book_insert_node(book, node);
    book_after_change(book);
    return 0;
}

int book_update(PhoneBook *book, ContactNode *node, const Contact *contact) {
    ContactNode *replacement = node_create(contact);

    // память выделяется заранее (при ошибке не теряем старый контакт)
    if (replacement == NULL) {
        return -1;
    }

    if (book_delete_node(book, node) != 0) {
        free(replacement);
        return -1;
    }

    book_insert_node(book, replacement);
    book_after_change(book);
    return 0;
}

int book_remove(PhoneBook *book, ContactNode *node) {
    if (book_delete_node(book, node) != 0) {
        return -1;
    }

    book_after_change(book);
    return 0;
}

static void clear_nodes(ContactNode *node) {
    if (node == NULL) {
        return;
    }

    clear_nodes(node->left);
    clear_nodes(node->right);
    free(node);
}

void book_clear(PhoneBook *book) {
    clear_nodes(book->root);
    book_init(book);
}
