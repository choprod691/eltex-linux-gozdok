#!/usr/bin/env bash
set -euo pipefail

if [[ ! -x ./taxi2 ]]; then
    echo "Сначала выполните make"
    exit 1
fi

WORK_DIR=$(mktemp -d)
CLI_PID=""

cleanup() {
    exec 3>&- || true

    if [[ -n "$CLI_PID" ]]; then
        kill -INT "$CLI_PID" 2>/dev/null || true
        wait "$CLI_PID" 2>/dev/null || true
    fi

    rm -rf "$WORK_DIR"
}
trap cleanup EXIT

wait_for_text() {
    local file=$1
    local text=$2

    for ((attempt = 0; attempt < 60; attempt++)); do
        if grep -Fq -- "$text" "$file" 2>/dev/null; then
            return 0
        fi

        sleep 0.1
    done

    echo "ОШИБКА: не появилась строка: $text"
    cat "$file" || true
    return 1
}

wait_for_count() {
    local file=$1
    local text=$2
    local expected=$3

    for ((attempt = 0; attempt < 60; attempt++)); do
        local count
        count=$(grep -Fc -- "$text" "$file" 2>/dev/null || true)

        if [[ "$count" -ge "$expected" ]]; then
            return 0
        fi

        sleep 0.1
    done

    echo "ОШИБКА: строка '$text' должна встретиться минимум $expected раз(а)"
    cat "$file" || true
    return 1
}

mkfifo "$WORK_DIR/commands.in"

stdbuf -oL -eL ./taxi2 <"$WORK_DIR/commands.in" \
    >"$WORK_DIR/cli.log" 2>&1 &
CLI_PID=$!

exec 3>"$WORK_DIR/commands.in"

wait_for_text "$WORK_DIR/cli.log" 'CLI управления такси'

printf 'create_driver\n' >&3
wait_for_text "$WORK_DIR/cli.log" 'CREATE driver'

DRIVER_A=$(sed -n 's/.*CREATE driver \([0-9][0-9]*\).*/\1/p' \
    "$WORK_DIR/cli.log" | tail -n 1)

printf 'create_driver\n' >&3

for ((attempt = 0; attempt < 50; attempt++)); do
    DRIVER_B=$(sed -n 's/.*CREATE driver \([0-9][0-9]*\).*/\1/p' \
        "$WORK_DIR/cli.log" | tail -n 1)

    if [[ -n "$DRIVER_B" && "$DRIVER_B" != "$DRIVER_A" ]]; then
        break
    fi

    sleep 0.1
done

if [[ -z "${DRIVER_A:-}" || -z "${DRIVER_B:-}" ||
      "$DRIVER_A" == "$DRIVER_B" ]]; then
    echo "Не удалось получить PID двух водителей"
    exit 1
fi

echo "Созданы водители: A=$DRIVER_A, B=$DRIVER_B"

printf 'send_task %s 2\n' "$DRIVER_A" >&3
wait_for_text "$WORK_DIR/cli.log" \
    "Driver $DRIVER_A: задача запущена на 2 с."

printf 'send_task %s 5\n' "$DRIVER_A" >&3
wait_for_text "$WORK_DIR/cli.log" "Driver $DRIVER_A: Busy"

printf 'get_status %s\n' "$DRIVER_A" >&3
printf 'get_drivers\n' >&3

wait_for_text "$WORK_DIR/cli.log" 'Запрошены статусы 2 водителей:'

printf 'send_task %s 1\n' "$DRIVER_B" >&3
wait_for_text "$WORK_DIR/cli.log" \
    "Driver $DRIVER_B: задача запущена на 1 с."

wait_for_text "$WORK_DIR/cli.log" \
    "Driver $DRIVER_B: задача завершена, Available"

wait_for_text "$WORK_DIR/cli.log" \
    "Driver $DRIVER_A: задача завершена, Available"

printf 'get_status %s\n' "$DRIVER_A" >&3
printf 'send_task %s 1\n' "$DRIVER_A" >&3

wait_for_text "$WORK_DIR/cli.log" \
    "Driver $DRIVER_A: задача запущена на 1 с."

# У водителя A должно быть уже два отдельных завершения задачи.
wait_for_count "$WORK_DIR/cli.log" \
    "Driver $DRIVER_A: задача завершена, Available" 2

printf 'get_status 999999\n' >&3
wait_for_text "$WORK_DIR/cli.log" 'Нет водителя с PID 999999'

printf 'quit\n' >&3
exec 3>&-

wait "$CLI_PID"
CLI_PID=""

grep -Fq "Driver $DRIVER_A: Busy" "$WORK_DIR/cli.log"
grep -Fq "Driver $DRIVER_A: Available" "$WORK_DIR/cli.log"
grep -Fq "Driver $DRIVER_B: Available" "$WORK_DIR/cli.log"
grep -Fq 'CLI завершает работу...' "$WORK_DIR/cli.log"

if kill -0 "$DRIVER_A" 2>/dev/null ||
   kill -0 "$DRIVER_B" 2>/dev/null; then
    echo "ОШИБКА: после выхода CLI остался процесс водителя"
    exit 1
fi

cat "$WORK_DIR/cli.log"

echo "Все проверки пройдены: fork, select, timerfd, Busy/Available и очистка работают."