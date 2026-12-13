#!/usr/bin/env bash

# проверка задания 6.2

set -euo pipefail

PROJECT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
cd "$PROJECT_DIR"

PROGRAM="./phone_book"
LIBRARY="./libcontacts.so"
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

# добавляет контакт с двумя обязательными полями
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

printf 'Сборка программы и динамической библиотеки\n'
make clean >/dev/null
make

# тестируемые программы должны найти libcontacts.so
export LD_LIBRARY_PATH="$PROJECT_DIR${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
printf '\nАвтоматические тесты\n'

[[ -s "$LIBRARY" ]] || fail 'Файл libcontacts.so не создан или пуст.'
LDD_OUTPUT=$(ldd "$PROGRAM")
require_contains "$LDD_OUTPUT" 'libcontacts.so' 'Динамическая компоновка'
if grep -F 'libcontacts.so' <<<"$LDD_OUTPUT" | grep -Fq 'not found'; then
    printf '%s\n' "$LDD_OUTPUT"
    fail 'Динамический загрузчик не находит libcontacts.so.'
fi
pass 'Makefile создаёт libcontacts.so, а загрузчик находит её через LD_LIBRARY_PATH'

SYMBOLS=$(nm -D --defined-only "$LIBRARY")
for SYMBOL in values_add values_clear contact_init book_init book_add \
              book_get book_update book_remove book_clear; do
    if ! grep -Eq "[[:space:]]${SYMBOL}$" <<<"$SYMBOLS"; then
        printf '%s\n' "$SYMBOLS"
        fail "В динамической библиотеке не найдена функция $SYMBOL."
    fi
done
pass 'Библиотека экспортирует все объявленные функции телефонной книги'

INPUT_FILE="$TEMP_DIR/empty.txt"
printf '1\n0\n' > "$INPUT_FILE"
OUTPUT=$("$PROGRAM" < "$INPUT_FILE")
require_contains "$OUTPUT" 'Телефонная книга пуста.' 'Пустая книга'
pass 'Вывод пустой телефонной книги'

INPUT_FILE="$TEMP_DIR/sorting.txt"
: > "$INPUT_FILE"
queue_add_minimal "$INPUT_FILE" 'Петров' 'Иван'
queue_add_minimal "$INPUT_FILE" 'Иванов' 'Борис'
queue_add_minimal "$INPUT_FILE" 'Сидоров' 'Олег'
queue_add_minimal "$INPUT_FILE" 'Иванов' 'Анна'
printf '1\n0\n' >> "$INPUT_FILE"
OUTPUT=$("$PROGRAM" < "$INPUT_FILE")
check_last_names "$OUTPUT" $'Иванов\nИванов\nПетров\nСидоров' 'Сортировка контактов'
ACTUAL_NAMES=$(sed -n 's/^Имя: \([^[:space:]][^[:space:]]*\)$/\1/p' <<<"$OUTPUT")
[[ "$ACTUAL_NAMES" == $'Анна\nБорис\nИван\nОлег' ]] || {
    printf '%s\n' "$OUTPUT"
    fail 'Контакты с одинаковой фамилией не отсортированы по имени.'
}
pass 'Добавление с сортировкой по фамилии и имени'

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
require_contains "$OUTPUT" 'Социальные сети: https://example.com/ivanova' 'Полный контакт'
require_contains "$OUTPUT" 'Мессенджеры: @ivanova' 'Полный контакт'
pass 'Сохранение необязательных полей и списков значений'

INPUT_FILE="$TEMP_DIR/editing.txt"
: > "$INPUT_FILE"
queue_add_minimal "$INPUT_FILE" 'Петров' 'Иван'
queue_add_minimal "$INPUT_FILE" 'Иванов' 'Анна'
queue_add_minimal "$INPUT_FILE" 'Сидоров' 'Олег'
# Петров — контакт №2. Меняем фамилию, остальные поля и списки оставляем.
{
    printf '3\n2\nАбрамов\n\n\n\n\n'
    printf '1\n1\n1\n1\n1\n0\n'
} >> "$INPUT_FILE"
OUTPUT=$("$PROGRAM" < "$INPUT_FILE")
require_contains "$OUTPUT" 'Изменения сохранены, порядок контактов обновлён.' 'Редактирование'
check_last_names "$OUTPUT" $'Абрамов\nИванов\nСидоров' 'Редактирование с пересортировкой'
pass 'После изменения фамилии контакт перемещается на новую позицию'

INPUT_FILE="$TEMP_DIR/deletion.txt"
: > "$INPUT_FILE"
queue_add_minimal "$INPUT_FILE" 'A' 'Name'
queue_add_minimal "$INPUT_FILE" 'B' 'Name'
queue_add_minimal "$INPUT_FILE" 'C' 'Name'
printf '4\n2\n1\n0\n' >> "$INPUT_FILE"
OUTPUT=$("$PROGRAM" < "$INPUT_FILE")
require_contains "$OUTPUT" 'Контакт удалён.' 'Удаление'
check_last_names "$OUTPUT" $'A\nC' 'Удаление из середины'
pass 'Удаление контакта из середины списка'

INPUT_FILE="$TEMP_DIR/menu_errors.txt"
printf 'abc\n5\n0\n' > "$INPUT_FILE"
OUTPUT=$("$PROGRAM" < "$INPUT_FILE")
require_contains "$OUTPUT" 'Введите целое число от 0 до 4.' 'Ошибки меню'
require_contains "$OUTPUT" 'Программа завершена.' 'Ошибки меню'
pass 'Ошибочный ввод пункта меню обрабатывается корректно'

# компонуется с динамической библиотекой, а не напрямую с contacts.c
cat > "$TEMP_DIR/list_logic_test.c" <<'EOF'
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "contacts.h"

static Contact make_contact(const char *last_name, const char *first_name) {
    Contact contact;
    contact_init(&contact);
    snprintf(contact.last_name, TEXT_LEN, "%s", last_name);
    snprintf(contact.first_name, TEXT_LEN, "%s", first_name);
    return contact;
}

static void add(PhoneBook *book, const char *last_name, const char *first_name) {
    Contact contact = make_contact(last_name, first_name);
    assert(book_add(book, &contact) != NULL);
}

static void check_name(const ContactNode *node, const char *last_name,
                       const char *first_name) {
    assert(node != NULL);
    assert(strcmp(node->data.last_name, last_name) == 0);
    assert(strcmp(node->data.first_name, first_name) == 0);
}

int main(void) {
    PhoneBook book;
    Contact updated;

    book_init(&book);
    assert(book.head == NULL && book.tail == NULL && book.count == 0);
    assert(book_get(&book, 0) == NULL);

    add(&book, "Петров", "Иван");
    add(&book, "Иванов", "Борис");
    add(&book, "Иванов", "Анна");
    add(&book, "Сидоров", "Олег");

    assert(book.count == 4);
    check_name(book.head, "Иванов", "Анна");
    check_name(book.head->next, "Иванов", "Борис");
    check_name(book.head->next->next, "Петров", "Иван");
    check_name(book.tail, "Сидоров", "Олег");
    assert(book.head->prev == NULL && book.tail->next == NULL);
    assert(book.head->next->prev == book.head);
    assert(book.tail->prev->next == book.tail);
    assert(book_get(&book, -1) == NULL && book_get(&book, 4) == NULL);

    /* Удаление из середины: соседние узлы должны соединиться друг с другом. */
    book_remove(&book, book.head->next->next);
    assert(book.count == 3);
    check_name(book.head->next->next, "Сидоров", "Олег");
    assert(book.head->next->next->prev == book.head->next);

    /* После изменения фамилии узел должен занять новую позицию. */
    updated = make_contact("Абрамов", "Иван");
    book_update(&book, book.head->next, &updated);
    assert(book.count == 3);
    check_name(book.head, "Абрамов", "Иван");
    assert(book.head->prev == NULL);
    assert(book.head->next->prev == book.head);

    /* Последовательно удаляем голову, хвост и единственный оставшийся узел. */
    book_remove(&book, book.head);
    assert(book.count == 2 && book.head->prev == NULL);
    book_remove(&book, book.tail);
    assert(book.count == 1 && book.head == book.tail);
    assert(book.head->prev == NULL && book.head->next == NULL);
    book_remove(&book, book.head);
    assert(book.head == NULL && book.tail == NULL && book.count == 0);

    add(&book, "Иванов", "Анна");
    book_clear(&book);
    assert(book.head == NULL && book.tail == NULL && book.count == 0);
    book_clear(&book);
    return 0;
}
EOF

if ! gcc -std=c11 -Wall -Wextra -Wpedantic \
    -I"$PROJECT_DIR" "$TEMP_DIR/list_logic_test.c" \
    -L"$PROJECT_DIR" -lcontacts -o "$TEMP_DIR/list_logic_test"; then
    fail 'Не удалось скомпоновать модульный тест с libcontacts.so.'
fi

CLIENT_DEPS=$(ldd "$TEMP_DIR/list_logic_test")
require_contains "$CLIENT_DEPS" 'libcontacts.so' 'Компоновка отдельного клиента'
if grep -F 'libcontacts.so' <<<"$CLIENT_DEPS" | grep -Fq 'not found'; then
    printf '%s\n' "$CLIENT_DEPS"
    fail 'Отдельный клиент не находит libcontacts.so при запуске.'
fi

if ! "$TEMP_DIR/list_logic_test"; then
    fail 'Модульный тест динамической библиотеки не пройден.'
fi
pass 'Отдельный клиент использует libcontacts.so и проверяет все связи списка'

printf '\nРезультат\n'
printf 'Успешно: %d\n' "$PASS_COUNT"
printf 'Ошибок: 0\n'
printf 'Все тесты пройдены.\n'
