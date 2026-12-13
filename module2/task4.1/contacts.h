#ifndef CONTACTS_H
#define CONTACTS_H

#define MAX_VALUES 5
#define TEXT_LEN 100

// список однотипных строк (телефон, адрес почты и т.д.)
typedef struct {
    char items[MAX_VALUES][TEXT_LEN];
    int count;
} ValueList;

// все сведения о человеке
typedef struct {
    char last_name[TEXT_LEN];
    char first_name[TEXT_LEN];
    char middle_name[TEXT_LEN];
    char workplace[TEXT_LEN];
    char position[TEXT_LEN];

    ValueList phones;
    ValueList emails;
    ValueList social_links;
    ValueList messengers;
} Contact;

// один элемент двухсвязного списка
typedef struct ContactNode ContactNode;

struct ContactNode {
    Contact data;
    ContactNode *prev;
    ContactNode *next;
};

// указатели на первый и последний элементы + количество контактов
typedef struct {
    ContactNode *head;
    ContactNode *tail;
    int count;
} PhoneBook;

// списки строк
int values_add(ValueList *list, const char *value);
void values_clear(ValueList *list);

// контакты и телефонная книга
void contact_init(Contact *contact);
void book_init(PhoneBook *book);
ContactNode *book_add(PhoneBook *book, const Contact *contact);
ContactNode *book_get(PhoneBook *book, int index);
void book_update(PhoneBook *book, ContactNode *node, const Contact *contact);
void book_remove(PhoneBook *book, ContactNode *node);
void book_clear(PhoneBook *book);

#endif
