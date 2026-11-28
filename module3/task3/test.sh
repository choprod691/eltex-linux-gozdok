#!/bin/bash
# Проверка practice3: обмен в обе стороны, /quit, очистка очередей.

rm -f log_a.txt log_b.txt

echo "Два участника с заранее заданным вводом"
( sleep 1; echo "Привет от A"; sleep 3; echo "/quit" ) | ./practice3 testchat > log_a.txt 2>&1 &
A=$!
sleep 0.3
( sleep 1.5; echo "Привет от B"; sleep 3 ) | ./practice3 testchat > log_b.txt 2>&1 &
B=$!

wait $A $B

echo
echo "Проверки"
grep -q "Привет от B" log_a.txt && echo "OK: A получил сообщение B" || echo "FAIL: A не получил B"
grep -q "Привет от A" log_b.txt && echo "OK: B получил сообщение A" || echo "FAIL: B не получил A"
grep -q "Собеседник завершил чат" log_b.txt && echo "OK: B получил уведомление о /quit" || echo "FAIL: B без уведомления"

if [ -z "$(ls /dev/mqueue 2>/dev/null)" ]; then
    echo "OK: /dev/mqueue пуст, очереди удалены"
else
    echo "FAIL: остались очереди:"; ls /dev/mqueue
fi