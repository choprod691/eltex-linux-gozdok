#!/usr/bin/env bash

# проверка задания 6.3

set -euo pipefail

PROJECT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
cd "$PROJECT_DIR"

PROGRAM="./calculator"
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

run_calculation() {
    local choice=$1
    local first=$2
    local second=$3

    printf '%s\n%s\n%s\n0\n' "$choice" "$first" "$second" | "$PROGRAM"
}

printf 'Сборка программы и плагинов\n'
make clean >/dev/null
make
printf '\nАвтоматические тесты\n'

[[ -x "$PROGRAM" ]] || fail 'Исполняемый файл calculator не создан.'
for NAME in add subtract multiply divide; do
    LIBRARY="plugins/$NAME.so"
    [[ -s "$LIBRARY" ]] || fail "Файл $LIBRARY не создан или пуст."
    SYMBOLS=$(nm -D --defined-only "$LIBRARY")
    if ! grep -Eq '[[:space:]]calculate$' <<<"$SYMBOLS"; then
        printf '%s\n' "$SYMBOLS"
        fail "Библиотека $LIBRARY не экспортирует calculate."
    fi
done
pass 'Собраны четыре плагина, каждый экспортирует функцию calculate'

OUTPUT=$(printf '0\n' | "$PROGRAM")
for NAME in add subtract multiply divide; do
    require_contains "$OUTPUT" "Загружена команда: $NAME" 'Загрузка плагинов'
done
ACTUAL_MENU=$(sed -n -E \
    's/^([1-4])\. (add|divide|multiply|subtract)$/\1. \2/p' <<<"$OUTPUT")
EXPECTED_MENU=$'1. add\n2. divide\n3. multiply\n4. subtract'
if [[ "$ACTUAL_MENU" != "$EXPECTED_MENU" ]]; then
    printf 'Ожидалось меню:\n%s\nФактическое меню:\n%s\n' \
        "$EXPECTED_MENU" "$ACTUAL_MENU"
    fail 'Команды меню не отсортированы по имени.'
fi
require_contains "$OUTPUT" 'Программа завершена.' 'Завершение программы'
pass 'Каталог сканируется, четыре команды загружаются и сортируются в меню'

OUTPUT=$(run_calculation 1 2.5 3.5)
require_contains "$OUTPUT" 'Результат: 6' 'Сложение'
pass 'add.so: 2.5 + 3.5 = 6'

OUTPUT=$(run_calculation 4 10.5 3.25)
require_contains "$OUTPUT" 'Результат: 7.25' 'Вычитание'
pass 'subtract.so: 10.5 - 3.25 = 7.25'

OUTPUT=$(run_calculation 3 -2.5 4)
require_contains "$OUTPUT" 'Результат: -10' 'Умножение'
pass 'multiply.so: -2.5 × 4 = -10'

OUTPUT=$(run_calculation 2 7 2)
require_contains "$OUTPUT" 'Результат: 3.5' 'Деление'
pass 'divide.so: 7 / 2 = 3.5'

OUTPUT=$(run_calculation 2 5 0)
require_contains "$OUTPUT" \
    'Операция divide не может быть выполнена с такими аргументами.' \
    'Деление на ноль'
require_contains "$OUTPUT" 'Программа завершена.' 'Деление на ноль'
pass 'Деление на ноль обрабатывается без аварийного завершения'

OUTPUT=$(printf 'abc\n5\n1\nxyz\n2\n3\n0\n' | "$PROGRAM")
require_contains "$OUTPUT" 'Введите целое число от 0 до 4.' 'Ошибка меню'
require_contains "$OUTPUT" 'Введите вещественное число.' 'Ошибка аргумента'
require_contains "$OUTPUT" 'Результат: 5' 'Повторный ввод после ошибок'
pass 'Ошибочный пункт меню и нечисловой аргумент запрашиваются повторно'

# проверяем неподходящие файлы и ошибочные каталоги
ERROR_PLUGINS="$TEMP_DIR/error_plugins"
mkdir -p "$ERROR_PLUGINS"
cp plugins/add.so "$ERROR_PLUGINS/add.so"
printf 'Это не динамическая библиотека.\n' > "$ERROR_PLUGINS/broken.so"
printf 'Этот файл не должен загружаться.\n' > "$ERROR_PLUGINS/notes.txt"
cat > "$TEMP_DIR/no_symbol.c" <<'EOF'
int another_function(void) {
    return 42;
}
EOF
gcc -std=c11 -Wall -Wextra -Wpedantic -fPIC -shared \
    "$TEMP_DIR/no_symbol.c" -o "$ERROR_PLUGINS/no_symbol.so"

OUTPUT=$(printf '0\n' | "$PROGRAM" "$ERROR_PLUGINS" 2>&1)
require_contains "$OUTPUT" 'Загружена команда: add' 'Пропуск ошибочных плагинов'
require_contains "$OUTPUT" 'Не удалось загрузить' 'Повреждённая библиотека'
require_contains "$OUTPUT" 'broken.so' 'Повреждённая библиотека'
require_contains "$OUTPUT" 'нет функции calculate' 'Библиотека без calculate'
if grep -Fq 'Загружена команда: notes' <<<"$OUTPUT"; then
    fail 'Файл notes.txt ошибочно загружен как плагин.'
fi

if OUTPUT=$("$PROGRAM" "$TEMP_DIR/does_not_exist" 2>&1); then
    fail 'Несуществующий каталог должен приводить к ошибке.'
fi
require_contains "$OUTPUT" 'Не удалось открыть каталог:' 'Несуществующий каталог'

EMPTY_DIR="$TEMP_DIR/empty_plugins"
mkdir -p "$EMPTY_DIR"
if OUTPUT=$("$PROGRAM" "$EMPTY_DIR" 2>&1); then
    fail 'Пустой каталог должен приводить к ошибке.'
fi
require_contains "$OUTPUT" 'В каталоге нет подходящих библиотек.' 'Пустой каталог'

if OUTPUT=$("$PROGRAM" plugins extra 2>&1); then
    fail 'Лишние аргументы командной строки должны приводить к ошибке.'
fi
require_contains "$OUTPUT" 'Использование:' 'Лишние аргументы'
pass 'Ошибочные плагины пропускаются, ошибки каталога и аргументов обрабатываются'

# новую операцию добавляет во временную копию каталога
EXTENDED_PLUGINS="$TEMP_DIR/extended_plugins"
mkdir -p "$EXTENDED_PLUGINS"
cp plugins/add.so plugins/subtract.so plugins/multiply.so plugins/divide.so \
    "$EXTENDED_PLUGINS/"
cat > "$TEMP_DIR/maximum.c" <<'EOF'
#include "operation.h"

int calculate(double a, double b, double *result) {
    if (result == 0) {
        return -1;
    }

    *result = a > b ? a : b;
    return 0;
}
EOF
gcc -std=c11 -Wall -Wextra -Wpedantic -fPIC -shared \
    -I"$PROJECT_DIR" "$TEMP_DIR/maximum.c" -o "$EXTENDED_PLUGINS/maximum.so"

OUTPUT=$(printf '3\n9\n12\n0\n' | "$PROGRAM" "$EXTENDED_PLUGINS")
require_contains "$OUTPUT" 'Загружена команда: maximum' 'Новый плагин'
require_contains "$OUTPUT" '3. maximum' 'Позиция нового плагина в меню'
require_contains "$OUTPUT" 'Результат: 12' 'Вычисление новым плагином'
pass 'maximum.so добавляет новую операцию без изменения основной программы'

printf '\nРезультат\n'
printf 'Успешно: %d\n' "$PASS_COUNT"
printf 'Ошибок: 0\n'
printf 'Все тесты пройдены.\n'
