#!/usr/bin/env bash
set -euo pipefail

if [[ $EUID -ne 0 ]]; then
    echo "Для RAW-сокетов запустите тест так: sudo ./test.sh"
    exit 1
fi

for program in server1 client1; do
    if [[ ! -x "./$program" ]]; then
        echo "Сначала выполните make"
        exit 1
    fi
done

WORK_DIR=$(mktemp -d)
SERVER_PID=""
A_PID=""
B_PID=""
C_PID=""

cleanup() {
    exec 3>&- || true
    exec 4>&- || true
    exec 5>&- || true

    for pid in "$A_PID" "$B_PID" "$C_PID" "$SERVER_PID"; do
        if [[ -n "$pid" ]]; then
            kill -INT "$pid" 2>/dev/null || true
        fi
    done

    for pid in "$A_PID" "$B_PID" "$C_PID" "$SERVER_PID"; do
        if [[ -n "$pid" ]]; then
            wait "$pid" 2>/dev/null || true
        fi
    done

    rm -rf "$WORK_DIR"
}
trap cleanup EXIT

wait_for_text() {
    local file=$1
    local text=$2

    for ((attempt = 0; attempt < 50; attempt++)); do
        if grep -Fq -- "$text" "$file" 2>/dev/null; then
            return 0
        fi

        sleep 0.1
    done

    echo "ОШИБКА: в $file не появилась строка: $text"
    echo "server.log"
    cat "$WORK_DIR/server.log" || true
    echo "client A"
    cat "$WORK_DIR/a.log" 2>/dev/null || true
    echo "client B"
    cat "$WORK_DIR/b.log" 2>/dev/null || true
    echo "client C"
    cat "$WORK_DIR/c.log" 2>/dev/null || true

    return 1
}

mkfifo "$WORK_DIR/a.in" "$WORK_DIR/b.in" "$WORK_DIR/c.in"

stdbuf -oL -eL ./server1 >"$WORK_DIR/server.log" 2>&1 &
SERVER_PID=$!

sleep 0.2
kill -0 "$SERVER_PID"

# клиент A: FIFO держит stdin открытым между отдельными командами
stdbuf -oL -eL ./client1 127.0.0.1 127.0.0.1 41001 \
    <"$WORK_DIR/a.in" >"$WORK_DIR/a.log" 2>&1 &
A_PID=$!
exec 3>"$WORK_DIR/a.in"

# клиент B имеет другой порт, значит и независимый счётчик
stdbuf -oL -eL ./client1 127.0.0.1 127.0.0.1 41002 \
    <"$WORK_DIR/b.in" >"$WORK_DIR/b.log" 2>&1 &
B_PID=$!
exec 4>"$WORK_DIR/b.in"

printf 'WAAAAAAAGH\n' >&3
wait_for_text "$WORK_DIR/a.log" 'Ответ: WAAAAAAAGH 1'

printf 'ping\n' >&3
wait_for_text "$WORK_DIR/a.log" 'Ответ: ping 2'

printf 'ping\n' >&4
wait_for_text "$WORK_DIR/b.log" 'Ответ: ping 1'

printf 'WAAAAAAAGH\n' >&3
wait_for_text "$WORK_DIR/a.log" 'Ответ: WAAAAAAAGH 3'

# А завершается командой /quit
printf '/quit\n' >&3
exec 3>&-
wait "$A_PID"
A_PID=""

wait_for_text "$WORK_DIR/server.log" 'CLOSE 127.0.0.1:41001'

# B завершается сигналом: клиент всё равно должен отправить CLOSE
kill -INT "$B_PID"
exec 4>&-
wait "$B_PID"
B_PID=""

# подключаемся с тем же ip:port, что был у A
# отсчёт должен начаться с 1
stdbuf -oL -eL ./client1 127.0.0.1 127.0.0.1 41001 \
    <"$WORK_DIR/c.in" >"$WORK_DIR/c.log" 2>&1 &
C_PID=$!
exec 5>"$WORK_DIR/c.in"

printf 'after-reconnect\n' >&5
wait_for_text "$WORK_DIR/c.log" 'Ответ: after-reconnect 1'

printf '/quit\n' >&5
exec 5>&-
wait "$C_PID"
C_PID=""

kill -INT "$SERVER_PID"
wait "$SERVER_PID"
SERVER_PID=""

grep -Fq '41001 #1: WAAAAAAAGH' "$WORK_DIR/server.log"
grep -Fq '41001 #2: ping' "$WORK_DIR/server.log"
grep -Fq '41002 #1: ping' "$WORK_DIR/server.log"
grep -Fq '41001 #3: WAAAAAAAGH' "$WORK_DIR/server.log"
grep -Fq '41001 #1: after-reconnect' "$WORK_DIR/server.log"
grep -Fq 'CLOSE 127.0.0.1:41002' "$WORK_DIR/server.log"

if [[ $(grep -Fc 'CLOSE 127.0.0.1:41001' \
        "$WORK_DIR/server.log") -ne 2 ]]; then
    echo "ОШИБКА: сервер должен получить два CLOSE от порта 41001"
    exit 1
fi

cat "$WORK_DIR/server.log"

echo "Все проверки пройдены: счётчики независимы, CLOSE работает, отсчёт сброшен."