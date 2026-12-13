#ifndef CONTACTS_H
#define CONTACTS_H

#define MAX_VALUES 5
#define TEXT_LEN 100
#define BALANCE_INTERVAL 5

typedef struct {
    char items[MAX_VALUES][TEXT_LEN];
    int count;
} ValueList;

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

// узел дерева поиска
typedef struct ContactNode {
    Contact data;
    struct ContactNode *left;
    struct ContactNode *right;
} ContactNode;

typedef struct {
    ContactNode *root;
    int count;
    int changes_since_balance;
} PhoneBook;

int values_add(ValueList *list, const char *value);
void values_clear(ValueList *list);

void contact_init(Contact *contact);
void book_init(PhoneBook *book);
int book_add(PhoneBook *book, const Contact *contact);
ContactNode *book_get(PhoneBook *book, int index);
int book_update(PhoneBook *book, ContactNode *node, const Contact *contact);
int book_remove(PhoneBook *book, ContactNode *node);
int book_rebalance(PhoneBook *book);
void book_clear(PhoneBook *book);

#endif
