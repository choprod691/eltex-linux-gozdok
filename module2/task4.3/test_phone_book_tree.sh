#!/usr/bin/env bash

# проверка задания 4.3

set -euo pipefail

PROJECT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
cd "$PROJECT_DIR"

PROGRAM="./phone_book"
TEMP_DIR=$(mktemp -d)
trap 'rm -rf "$TEMP_DIR"' EXIT

PASS_COUNT=0

pass() {
    PASS_COUNT=$((PASS_COUNT + 1))
    printf '[PASS] %s\n' "$1"
}

fail() {
    printf '[FAIL] %s\n' "$1"
    exit 1
}

require_contains() {
    local output=$1
    local expected=$2
    local test_name=$3

    if ! grep -Fq -- "$expected" <<<"$output"; then
        printf '%s\n' "$output"
        fail "$test_name: не найдена строка '$expected'"
    fi
}

# добавляет в сценарий контакт с двумя обязательными полями
queue_add_minimal() {
    local input_file=$1
    local last_name=$2
    local first_name=$3

    {
        printf '2\n%s\n%s\n' "$last_name" "$first_name"
        for _ in {1..7}; do
            printf '\n'
        done
    } >> "$input_file"
}

check_last_names() {
    local output=$1
    local expected=$2
    local test_name=$3
    local actual

    actual=$(sed -n 's/^Фамилия: \([^[:space:]][^[:space:]]*\)$/\1/p' <<<"$output")
    if [[ "$actual" != "$expected" ]]; then
        printf 'Ожидался порядок:\n%s\nФактический порядок:\n%s\n' \
            "$expected" "$actual"
        fail "$test_name"
    fi
}

printf 'Сборка программы\n'
make clean >/dev/null
make
printf '\nАвтоматические тесты\n'

INPUT_FILE="$TEMP_DIR/empty.txt"
printf '1\n0\n' > "$INPUT_FILE"
OUTPUT=$("$PROGRAM" < "$INPUT_FILE")
require_contains "$OUTPUT" 'Телефонная книга пуста.' 'Пустое дерево'
pass 'Вывод пустой телефонной книги'

INPUT_FILE="$TEMP_DIR/sorting.txt"
: > "$INPUT_FILE"
queue_add_minimal "$INPUT_FILE" 'Петров' 'Иван'
queue_add_minimal "$INPUT_FILE" 'Иванов' 'Борис'
queue_add_minimal "$INPUT_FILE" 'Сидоров' 'Олег'
queue_add_minimal "$INPUT_FILE" 'Иванов' 'Анна'
printf '1\n0\n' >> "$INPUT_FILE"
OUTPUT=$("$PROGRAM" < "$INPUT_FILE")
check_last_names "$OUTPUT" $'Иванов\nИванов\nПетров\nСидоров' 'Сортировка дерева'
ACTUAL_NAMES=$(sed -n 's/^Имя: \([^[:space:]][^[:space:]]*\)$/\1/p' <<<"$OUTPUT")
[[ "$ACTUAL_NAMES" == $'Анна\nБорис\nИван\nОлег' ]] || {
    printf '%s\n' "$OUTPUT"
    fail 'Контакты с одинаковой фамилией не отсортированы по имени.'
}
pass 'Центрированный обход выводит контакты по фамилии и имени'

INPUT_FILE="$TEMP_DIR/required.txt"
printf '2\n\nИванов\n\nАнна\n' > "$INPUT_FILE"
for _ in {1..7}; do
    printf '\n' >> "$INPUT_FILE"
done
printf '1\n0\n' >> "$INPUT_FILE"
OUTPUT=$("$PROGRAM" < "$INPUT_FILE")
require_contains "$OUTPUT" 'Это поле обязательно.' 'Обязательные поля'
check_last_names "$OUTPUT" 'Иванов' 'Обязательные поля'
pass 'Пустые фамилия и имя запрашиваются повторно'

INPUT_FILE="$TEMP_DIR/full_contact.txt"
cat > "$INPUT_FILE" <<'EOF'
2
Иванов
Анна
Сергеевна
Университет
Преподаватель
+7-111-11-11
+7-222-22-22

ivanova@example.com

https://example.com/ivanova

@ivanova

1
0
EOF
OUTPUT=$("$PROGRAM" < "$INPUT_FILE")
require_contains "$OUTPUT" 'Отчество: Сергеевна' 'Полный контакт'
require_contains "$OUTPUT" 'Место работы: Университет' 'Полный контакт'
require_contains "$OUTPUT" 'Должность: Преподаватель' 'Полный контакт'
require_contains "$OUTPUT" 'Телефоны: +7-111-11-11; +7-222-22-22' 'Полный контакт'
require_contains "$OUTPUT" 'Электронная почта: ivanova@example.com' 'Полный контакт'
require_contains "$OUTPUT" 'Мессенджеры: @ivanova' 'Полный контакт'
pass 'Сохранение необязательных полей и списков значений'

INPUT_FILE="$TEMP_DIR/editing.txt"
: > "$INPUT_FILE"
queue_add_minimal "$INPUT_FILE" 'Петров' 'Иван'
queue_add_minimal "$INPUT_FILE" 'Иванов' 'Анна'
queue_add_minimal "$INPUT_FILE" 'Сидоров' 'Олег'
# меняем фамилию контакта 2
{
    printf '3\n2\nАбрамов\n\n\n\n\n'
    printf '1\n1\n1\n1\n1\n0\n'
} >> "$INPUT_FILE"
OUTPUT=$("$PROGRAM" < "$INPUT_FILE")
require_contains "$OUTPUT" 'Изменения сохранены, контакт заново вставлен в дерево.' 'Редактирование'
check_last_names "$OUTPUT" $'Абрамов\nИванов\nСидоров' 'Редактирование дерева'
pass 'После изменения фамилии контакт повторно вставляется в дерево'

INPUT_FILE="$TEMP_DIR/deletion.txt"
: > "$INPUT_FILE"
queue_add_minimal "$INPUT_FILE" 'A' 'Name'
queue_add_minimal "$INPUT_FILE" 'B' 'Name'
queue_add_minimal "$INPUT_FILE" 'C' 'Name'
printf '4\n2\n1\n0\n' >> "$INPUT_FILE"
OUTPUT=$("$PROGRAM" < "$INPUT_FILE")
require_contains "$OUTPUT" 'Контакт удалён.' 'Удаление'
check_last_names "$OUTPUT" $'A\nC' 'Удаление из дерева'
pass 'Удаление контакта через меню с сохранением порядка'

INPUT_FILE="$TEMP_DIR/balancing.txt"
: > "$INPUT_FILE"
for LAST_NAME in A B C D E; do
    queue_add_minimal "$INPUT_FILE" "$LAST_NAME" 'Name'
done
printf '1\n5\n0\n' >> "$INPUT_FILE"
OUTPUT=$("$PROGRAM" < "$INPUT_FILE")
require_contains "$OUTPUT" 'Выполнена периодическая балансировка дерева.' 'Автоматическая балансировка'
check_last_names "$OUTPUT" $'A\nB\nC\nD\nE' 'Порядок после балансировки'
pass 'После пяти изменений выполняется автоматическая балансировка'
require_contains "$OUTPUT" 'Дерево сбалансировано.' 'Ручная балансировка'
pass 'Пункт меню выполняет балансировку вручную'

INPUT_FILE="$TEMP_DIR/menu_errors.txt"
printf 'abc\n6\n0\n' > "$INPUT_FILE"
OUTPUT=$("$PROGRAM" < "$INPUT_FILE")
require_contains "$OUTPUT" 'Введите целое число от 0 до 5.' 'Ошибки меню'
require_contains "$OUTPUT" 'Программа завершена.' 'Ошибки меню'
pass 'Ошибочный ввод пункта меню обрабатывается корректно'

# проверка формы дерева и операций без ввода
cat > "$TEMP_DIR/tree_logic_test.c" <<'EOF'
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "contacts.h"

static int height(const ContactNode *node) {
    int left;
    int right;

    if (node == NULL) return 0;
    left = height(node->left);
    right = height(node->right);
    return 1 + (left > right ? left : right);
}

static Contact make_contact(const char *last_name) {
    Contact contact;
    contact_init(&contact);
    snprintf(contact.last_name, TEXT_LEN, "%s", last_name);
    snprintf(contact.first_name, TEXT_LEN, "Name");
    return contact;
}

static void add(PhoneBook *book, const char *last_name) {
    Contact contact = make_contact(last_name);
    assert(book_add(book, &contact) == 0);
}

static void check_order(PhoneBook *book, const char *expected[], int count) {
    assert(book->count == count);
    for (int i = 0; i < count; i++) {
        ContactNode *node = book_get(book, i);
        assert(node != NULL);
        assert(strcmp(node->data.last_name, expected[i]) == 0);
    }
}

int main(void) {
    PhoneBook book;
    const char *initial[] = {"A", "B", "C", "D", "E", "F", "G"};
    const char *after_delete[] = {"A", "B", "D", "E", "F", "G"};
    const char *after_update[] = {"B", "D", "E", "F", "G", "Z"};
    Contact updated;

    book_init(&book);
    for (int i = 0; i < 7; i++) {
        add(&book, initial[i]);
        if (i == 4) {
            assert(book.changes_since_balance == 0);
            assert(height(book.root) == 3);
            assert(strcmp(book.root->data.last_name, "C") == 0);
        }
    }
    check_order(&book, initial, 7);

    /* C — корень с двумя потомками после первой балансировки. */
    assert(book_remove(&book, book_get(&book, 2)) == 0);
    check_order(&book, after_delete, 6);

    updated = make_contact("Z");
    assert(book_update(&book, book_get(&book, 0), &updated) == 0);
    check_order(&book, after_update, 6);

    assert(book_rebalance(&book) == 0);
    assert(height(book.root) == 3);
    assert(book.changes_since_balance == 0);
    check_order(&book, after_update, 6);

    book_clear(&book);
    assert(book.root == NULL && book.count == 0);
    assert(book.changes_since_balance == 0);
    return 0;
}
EOF

if ! gcc -std=c11 -Wall -Wextra -Wpedantic \
    -I"$PROJECT_DIR" "$TEMP_DIR/tree_logic_test.c" "$PROJECT_DIR/contacts.c" \
    -o "$TEMP_DIR/tree_logic_test"; then
    fail 'Не удалось собрать модульный тест дерева.'
fi

if ! "$TEMP_DIR/tree_logic_test"; then
    fail 'Модульный тест дерева не пройден.'
fi
pass 'Высота дерева, удаление корня, редактирование и ручная балансировка'

printf '\nРезультат\n'
printf 'Успешно: %d\n' "$PASS_COUNT"
printf 'Ошибок: 0\n'
printf 'Все тесты пройдены.\n'
