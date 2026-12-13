#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "contacts.h"

// ввод

static void read_line(const char *prompt, char buffer[], int size) {
    int ch;

    printf("%s", prompt);

    if (fgets(buffer, size, stdin) == NULL) {
        printf("\nВвод завершён.\n");
        exit(0);
    }

    if (strchr(buffer, '\n') == NULL) {
        while ((ch = getchar()) != '\n' && ch != EOF) {
        }
    }

    buffer[strcspn(buffer, "\r\n")] = '\0';
}

static void read_required_field(const char *prompt, char field[], int size) {
    do {
        read_line(prompt, field, size);

        if (field[0] == '\0') {
            printf("Это поле обязательно. Пожалуйста, введите значение.\n");
        }
    } while (field[0] == '\0');
}

static int read_int(const char *prompt, int min, int max) {
    char line[TEXT_LEN];
    char extra;
    int value;

    while (1) {
        read_line(prompt, line, TEXT_LEN);

        if (sscanf(line, " %d %c", &value, &extra) == 1 &&
            value >= min && value <= max) {
            return value;
        }

        printf("Введите целое число от %d до %d.\n", min, max);
    }
}

static void read_list(const char *title, ValueList *list) {
    char value[TEXT_LEN];

    values_clear(list);
    printf("\n%s. Можно ввести до %d значений.\n", title, MAX_VALUES);

    while (list->count < MAX_VALUES) {
        printf("Значение %d (Enter — закончить ввод списка): ",
               list->count + 1);
        read_line("", value, TEXT_LEN);

        if (value[0] == '\0') {
            break;
        }

        values_add(list, value);
    }

    if (list->count == MAX_VALUES) {
        printf("Достигнуто максимальное количество значений.\n");
    }
}

// вывод

static void print_list(const char *title, const ValueList *list) {
    printf("%s: ", title);

    if (list->count == 0) {
        printf("не указано");
    } else {
        for (int i = 0; i < list->count; i++) {
            printf("%s", list->items[i]);

            if (i + 1 < list->count) {
                printf("; ");
            }
        }
    }

    printf("\n");
}

static void print_contact(const Contact *contact, int number) {
    printf("\nКонтакт №%d\n", number);
    printf("Фамилия: %s\n", contact->last_name);
    printf("Имя: %s\n", contact->first_name);

    if (contact->middle_name[0] != '\0') {
        printf("Отчество: %s\n", contact->middle_name);
    }
    if (contact->workplace[0] != '\0') {
        printf("Место работы: %s\n", contact->workplace);
    }
    if (contact->position[0] != '\0') {
        printf("Должность: %s\n", contact->position);
    }

    print_list("Телефоны", &contact->phones);
    print_list("Электронная почта", &contact->emails);
    print_list("Социальные сети", &contact->social_links);
    print_list("Мессенджеры", &contact->messengers);
}

static void print_contacts_branch(const ContactNode *node, int *number) {
    if (node == NULL) {
        return;
    }

    print_contacts_branch(node->left, number);
    print_contact(&node->data, *number);
    (*number)++;
    print_contacts_branch(node->right, number);
}

static void print_all_contacts(const PhoneBook *book) {
    int number = 1;

    if (book->root == NULL) {
        printf("\nТелефонная книга пуста.\n");
        return;
    }

    print_contacts_branch(book->root, &number);
}

// добавление

static void report_periodic_balance(const PhoneBook *book) {
    if (book->changes_since_balance == 0) {
        printf("Выполнена периодическая балансировка дерева.\n");
    }
}

static void add_contact(PhoneBook *book) {
    Contact contact;

    contact_init(&contact);

    printf("\nДобавление контакта\n");
    printf("Фамилия и имя обязательны. Остальные поля можно пропустить,\n");
    printf("нажав Enter.\n");

    read_required_field("Фамилия: ", contact.last_name, TEXT_LEN);
    read_required_field("Имя: ", contact.first_name, TEXT_LEN);
    read_line("Отчество: ", contact.middle_name, TEXT_LEN);
    read_line("Место работы: ", contact.workplace, TEXT_LEN);
    read_line("Должность: ", contact.position, TEXT_LEN);

    read_list("Номера телефонов", &contact.phones);
    read_list("Адреса электронной почты", &contact.emails);
    read_list("Ссылки на страницы в социальных сетях", &contact.social_links);
    read_list("Профили в мессенджерах", &contact.messengers);

    if (book_add(book, &contact) != 0) {
        printf("Не удалось добавить контакт: недостаточно памяти.\n");
        return;
    }

    printf("Контакт добавлен в дерево.\n");
    report_periodic_balance(book);
}

// выбор и редактирование

static void print_contact_choices(const ContactNode *node, int *number) {
    if (node == NULL) {
        return;
    }

    print_contact_choices(node->left, number);
    printf("%d. %s %s\n", *number,
           node->data.last_name, node->data.first_name);
    (*number)++;
    print_contact_choices(node->right, number);
}

static ContactNode *choose_contact(PhoneBook *book) {
    int choice;
    int number = 1;

    if (book->count == 0) {
        printf("\nТелефонная книга пуста.\n");
        return NULL;
    }

    printf("\nДоступные контакты:\n");
    print_contact_choices(book->root, &number);

    choice = read_int("Номер контакта (0 — отмена): ", 0, book->count);

    if (choice == 0) {
        return NULL;
    }

    return book_get(book, choice - 1);
}

static void edit_required_field(const char *title, char field[], int size) {
    char value[TEXT_LEN];

    printf("\n%s. Текущее значение: %s\n", title, field);
    read_line("Новое значение (Enter — оставить без изменений): ",
              value, TEXT_LEN);

    if (value[0] != '\0') {
        snprintf(field, size, "%s", value);
    }
}

static void edit_optional_field(const char *title, char field[], int size) {
    char value[TEXT_LEN];

    printf("\n%s. Текущее значение: %s\n", title,
           field[0] == '\0' ? "не указано" : field);
    read_line("Новое значение (Enter — оставить, '-' — очистить): ",
              value, TEXT_LEN);

    if (value[0] == '\0') {
        return;
    }

    if (strcmp(value, "-") == 0) {
        field[0] = '\0';
    } else {
        snprintf(field, size, "%s", value);
    }
}

static void edit_list(const char *title, ValueList *list) {
    int action;

    printf("\n");
    print_list(title, list);
    action = read_int("1 — оставить, 2 — заменить список, 3 — очистить: ",
                      1, 3);

    if (action == 2) {
        read_list(title, list);
    } else if (action == 3) {
        values_clear(list);
        printf("Список очищен.\n");
    }
}

static void edit_contact(PhoneBook *book) {
    ContactNode *node = choose_contact(book);
    Contact updated;

    if (node == NULL) {
        return;
    }

    updated = node->data;

    printf("\nРедактирование контакта\n");
    edit_required_field("Фамилия", updated.last_name, TEXT_LEN);
    edit_required_field("Имя", updated.first_name, TEXT_LEN);
    edit_optional_field("Отчество", updated.middle_name, TEXT_LEN);
    edit_optional_field("Место работы", updated.workplace, TEXT_LEN);
    edit_optional_field("Должность", updated.position, TEXT_LEN);

    edit_list("Телефоны", &updated.phones);
    edit_list("Электронная почта", &updated.emails);
    edit_list("Социальные сети", &updated.social_links);
    edit_list("Мессенджеры", &updated.messengers);

    if (book_update(book, node, &updated) != 0) {
        printf("Не удалось сохранить изменения.\n");
        return;
    }

    printf("Изменения сохранены, контакт заново вставлен в дерево.\n");
    report_periodic_balance(book);
}

// удаление

static void delete_contact(PhoneBook *book) {
    ContactNode *node = choose_contact(book);

    if (node == NULL) {
        return;
    }

    if (book_remove(book, node) != 0) {
        printf("Не удалось удалить контакт.\n");
        return;
    }

    printf("Контакт удалён.\n");
    report_periodic_balance(book);
}

// мейн

int main(void) {
    PhoneBook book;
    int choice;

    book_init(&book);

    do {
        printf("\nТЕЛЕФОННАЯ КНИГА\n");
        printf("Контактов: %d\n", book.count);
        printf("1. Показать все контакты\n");
        printf("2. Добавить контакт\n");
        printf("3. Редактировать контакт\n");
        printf("4. Удалить контакт\n");
        printf("5. Сбалансировать дерево сейчас\n");
        printf("0. Выйти\n");

        choice = read_int("Выберите действие: ", 0, 5);

        switch (choice) {
            case 1:
                print_all_contacts(&book);
                break;
            case 2:
                add_contact(&book);
                break;
            case 3:
                edit_contact(&book);
                break;
            case 4:
                delete_contact(&book);
                break;
            case 5:
                if (book_rebalance(&book) == 0) {
                    printf("Дерево сбалансировано.\n");
                } else {
                    printf("Не удалось сбалансировать дерево: недостаточно памяти.\n");
                }
                break;
            case 0:
                printf("Программа завершена.\n");
                break;
        }
    } while (choice != 0);

    book_clear(&book);
    return 0;
}
