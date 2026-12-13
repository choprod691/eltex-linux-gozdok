#!/usr/bin/env bash

# проверка задания 3.2

set -euo pipefail

PROJECT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
cd "$PROJECT_DIR"

PROGRAM="./network_simulator"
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

printf 'Сборка программы\n'
make clean >/dev/null
make
printf '\nАвтоматические тесты\n'

# при маске "/0" все адреса относятся к одной сети
OUTPUT=$("$PROGRAM" 192.168.1.1 0.0.0.0 5)
require_contains "$OUTPUT" 'Адрес подсети: 0.0.0.0' 'Маска /0'
require_contains "$OUTPUT" 'Своя подсеть: 5 шт. (100.00%)' 'Маска /0'
require_contains "$OUTPUT" 'Другие сети:  0 шт. (0.00%)' 'Маска /0'
PACKET_LINES=$(grep -c '^Пакет' <<<"$OUTPUT")
[[ "$PACKET_LINES" -eq 5 ]] || fail 'Маска /0: выведено не пять пакетов.'
pass 'Маска /0: все пять пакетов отнесены к своей подсети'

# обычный запуск, проверяем адрес сети и согласованность статистики
OUTPUT=$("$PROGRAM" 192.168.1.1 255.255.255.0 8)
require_contains "$OUTPUT" 'Адрес подсети: 192.168.1.0' 'Маска /24'
PACKET_LINES=$(grep -c '^Пакет' <<<"$OUTPUT")
[[ "$PACKET_LINES" -eq 8 ]] || fail 'Маска /24: выведено не восемь пакетов.'
LOCAL_COUNT=$(sed -n 's/^Своя подсеть: \([0-9][0-9]*\) шт.*/\1/p' <<<"$OUTPUT")
REMOTE_COUNT=$(sed -n 's/^Другие сети:  \([0-9][0-9]*\) шт.*/\1/p' <<<"$OUTPUT")
[[ -n "$LOCAL_COUNT" && -n "$REMOTE_COUNT" ]] || fail 'Маска /24: нет статистики.'
((LOCAL_COUNT + REMOTE_COUNT == 8)) || fail 'Маска /24: сумма категорий не равна N.'
pass 'Маска /24: количество пакетов и статистика согласованы'

# предельная маска "/32"
OUTPUT=$("$PROGRAM" 192.168.1.1 255.255.255.255 2)
require_contains "$OUTPUT" 'Адрес подсети: 192.168.1.1' 'Маска /32'
PACKET_LINES=$(grep -c '^Пакет' <<<"$OUTPUT")
[[ "$PACKET_LINES" -eq 2 ]] || fail 'Маска /32: выведено не два пакета.'
pass 'Маска /32: корректный запуск и генерация пакетов'

# проверки ошибочных аргументов
set +e
OUTPUT=$("$PROGRAM" 999.1.1.1 255.255.255.0 3 2>&1)
STATUS=$?
set -e
[[ "$STATUS" -ne 0 ]] || fail 'Неверный IP: программа должна вернуть ошибку.'
require_contains "$OUTPUT" 'Ошибка: неверный IPv4-адрес шлюза.' 'Неверный IP'
pass 'Неправильный IP-адрес отклоняется'

set +e
OUTPUT=$("$PROGRAM" 192.168.1.1 255.0.255.0 3 2>&1)
STATUS=$?
set -e
[[ "$STATUS" -ne 0 ]] || fail 'Разорванная маска: программа должна вернуть ошибку.'
require_contains "$OUTPUT" 'Ошибка: в маске единицы должны идти слева без разрывов.' 'Разорванная маска'
pass 'Разорванная маска отклоняется'

set +e
OUTPUT=$("$PROGRAM" 192.168.1.1 255.255.255.0 0 2>&1)
STATUS=$?
set -e
[[ "$STATUS" -ne 0 ]] || fail 'N = 0: программа должна вернуть ошибку.'
require_contains "$OUTPUT" 'Ошибка: количество пакетов должно быть положительным целым числом.' 'N = 0'
pass 'Нулевое количество пакетов отклоняется'

set +e
OUTPUT=$("$PROGRAM" 192.168.1.1 255.255.255.0 12x 2>&1)
STATUS=$?
set -e
[[ "$STATUS" -ne 0 ]] || fail 'N = 12x: программа должна вернуть ошибку.'
require_contains "$OUTPUT" 'Ошибка: количество пакетов должно быть положительным целым числом.' 'N = 12x'
pass 'Нечисловое количество пакетов отклоняется'

set +e
OUTPUT=$("$PROGRAM" 2>&1)
STATUS=$?
set -e
[[ "$STATUS" -ne 0 ]] || fail 'Отсутствие аргументов: программа должна вернуть ошибку.'
require_contains "$OUTPUT" 'Использование:' 'Отсутствие аргументов'
pass 'При отсутствии аргументов выводится справка'

# проверка логики IPv4 без зависимости от rand()
cat > "$TEMP_DIR/ipv4_logic_test.c" <<'EOF'
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "ipv4.h"

static uint32_t address(const char *text) {
    uint32_t value;
    assert(ipv4_parse(text, &value) == 0);
    return value;
}

int main(void) {
    uint32_t gateway = address("192.168.1.1");
    uint32_t local = address("192.168.1.55");
    uint32_t remote = address("192.168.2.55");
    uint32_t mask24 = address("255.255.255.0");
    uint32_t mask25 = address("255.255.255.128");
    char text[IPV4_TEXT_SIZE];

    assert(ipv4_same_network(gateway, local, mask24));
    assert(!ipv4_same_network(gateway, remote, mask24));
    assert(ipv4_same_network(gateway, address("192.168.1.100"), mask25));
    assert(!ipv4_same_network(gateway, address("192.168.1.129"), mask25));

    assert(ipv4_is_valid_mask(address("0.0.0.0")));
    assert(ipv4_is_valid_mask(mask24));
    assert(ipv4_is_valid_mask(address("255.255.255.255")));
    assert(!ipv4_is_valid_mask(address("255.0.255.0")));

    ipv4_to_string(local, text, sizeof(text));
    assert(strcmp(text, "192.168.1.55") == 0);
    return 0;
}
EOF

if ! gcc -std=c11 -Wall -Wextra -Wpedantic \
    -I"$PROJECT_DIR" "$TEMP_DIR/ipv4_logic_test.c" "$PROJECT_DIR/ipv4.c" \
    -o "$TEMP_DIR/ipv4_logic_test"; then
    fail 'Не удалось собрать детерминированный тест IPv4.'
fi

if ! "$TEMP_DIR/ipv4_logic_test"; then
    fail 'Детерминированный тест IPv4 не пройден.'
fi
pass 'Детерминированная проверка /24, /25, масок и преобразования адресов'

printf '\nРезультат\n'
printf 'Успешно: %d\n' "$PASS_COUNT"
printf 'Ошибок: 0\n'
printf 'Все тесты пройдены.\n'
