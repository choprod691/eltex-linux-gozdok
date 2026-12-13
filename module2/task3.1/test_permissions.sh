#!/usr/bin/env bash

# проверка задания 3.1

set -euo pipefail

PROJECT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
cd "$PROJECT_DIR"

PROGRAM="./permissions"
TEMP_DIR=$(mktemp -d)
trap 'rm -rf "$TEMP_DIR"' EXIT

PASS_COUNT=0
FAIL_COUNT=0

print_failure() {
    local test_name=$1
    local expected=$2
    local output=$3

    printf '[FAIL] %s\n' "$test_name"
    printf '       Не найдена строка: %s\n' "$expected"
    printf '       Вывод программы:\n%s\n' "$output"
    FAIL_COUNT=$((FAIL_COUNT + 1))
}

# Параметры: название теста, входные данные, ожидаемые строки вывода.
check_output() {
    local test_name=$1
    local input=$2
    local output
    local expected

    shift 2

    if ! output=$(printf '%b' "$input" | "$PROGRAM"); then
        printf '[FAIL] %s — программа завершилась с ошибкой.\n' "$test_name"
        FAIL_COUNT=$((FAIL_COUNT + 1))
        return
    fi

    for expected in "$@"; do
        if ! grep -Fq -- "$expected" <<<"$output"; then
            print_failure "$test_name" "$expected" "$output"
            return
        fi
    done

    printf '[PASS] %s\n' "$test_name"
    PASS_COUNT=$((PASS_COUNT + 1))
}

printf 'Сборка программы\n'
make clean >/dev/null
make
printf '\nАвтоматические тесты\n'

check_output \
    'Восьмеричный ввод 754' \
    '1\n754\n0\n' \
    'Буквенное представление: rwxr-xr--' \
    'Цифровое представление:  754' \
    'Битовое представление:   111 101 100'

check_output \
    'Буквенный ввод rwxr-xr--' \
    '1\nrwxr-xr--\n0\n' \
    'Цифровое представление:  754' \
    'Битовое представление:   111 101 100'

check_output \
    'Нулевая маска' \
    '1\n---------\n0\n' \
    'Буквенное представление: ---------' \
    'Цифровое представление:  000' \
    'Битовое представление:   000 000 000'

check_output \
    'Недопустимая восьмеричная запись не меняет маску' \
    '1\n644\n1\n788\n4\n0\n' \
    'Ошибка: используйте восьмеричное число до 0777' \
    'Буквенное представление: rw-r--r--' \
    'Цифровое представление:  644'

check_output \
    'Последовательность chmod-подобных команд' \
    '1\n644\n3\nu+x\n3\na=r\n3\nug+rw\n3\nu=rwx,g=rx,o=\n3\nu+x,g-w,o+r\n0\n' \
    'Цифровое представление:  744' \
    'Цифровое представление:  444' \
    'Цифровое представление:  664' \
    'Цифровое представление:  750' \
    'Буквенное представление: rwxr-xr--' \
    'Цифровое представление:  754'

check_output \
    'Ошибочная команда не меняет маску' \
    '1\n754\n3\nu+rwz\n4\n0\n' \
    'Ошибка: неверная команда. Текущая маска не изменена.' \
    'Буквенное представление: rwxr-xr--' \
    'Цифровое представление:  754'

SAMPLE_FILE="$TEMP_DIR/sample.txt"
printf 'Файл для проверки stat.\n' > "$SAMPLE_FILE"
chmod 640 "$SAMPLE_FILE"

check_output \
    'Получение прав файла через stat и виртуальное изменение' \
    "2\n$SAMPLE_FILE\n3\na=rwx\n0\n" \
    'Буквенное представление: rw-r-----' \
    'Цифровое представление:  640' \
    'Битовое представление:   110 100 000' \
    'Буквенное представление: rwxrwxrwx' \
    'Цифровое представление:  777'

ACTUAL_MODE=$(stat -c '%a' "$SAMPLE_FILE")
if [[ "$ACTUAL_MODE" == '640' ]]; then
    printf '[PASS] Права файла не изменились\n'
    PASS_COUNT=$((PASS_COUNT + 1))
else
    printf '[FAIL] Права файла изменились: %s вместо 640.\n' \
        "$ACTUAL_MODE"
    FAIL_COUNT=$((FAIL_COUNT + 1))
fi

check_output \
    'Обработка несуществующего файла' \
    "2\n$TEMP_DIR/not_found.txt\n0\n" \
    'Не удалось получить сведения о файле:'

check_output \
    'Обработка ошибочного пункта меню' \
    'abc\n0\n' \
    'Ошибка: введите одно целое число.' \
    'Программа завершена.'

printf '\nРезультат\n'
printf 'Успешно: %d\n' "$PASS_COUNT"
printf 'Ошибок: %d\n' "$FAIL_COUNT"

if ((FAIL_COUNT > 0)); then
    exit 1
fi

printf 'Все тесты пройдены.\n'
