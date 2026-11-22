#!/bin/bash
# Проверка practice2: роли, рассылка по темам, завершение по Ctrl+C брокера.

rm -f log_*.txt

echo "1. Клиент без брокера: понятная ошибка"
./practice2 -p news
echo

echo "2. Брокер + попытка запустить второго"
./practice2 -b > log_broker.txt 2>&1 &
BROKER=$!
sleep 0.3
./practice2 -b
echo

echo "3. Подписчики: sub1(news,sports), sub2(news), sub3(weather)"
./practice2 -s news sports > log_sub1.txt 2>&1 &
SUB1=$!
./practice2 -s news > log_sub2.txt 2>&1 &
SUB2=$!
./practice2 -s weather > log_sub3.txt 2>&1 &
SUB3=$!
sleep 0.5

echo "4. Издатель news, ждём 5 секунд"
./practice2 -p news > log_pub.txt 2>&1 &
PUB=$!
sleep 5

echo "5. Ctrl+C брокеру"
kill -INT $BROKER
sleep 1.5
echo

echo "Проверки"
grep -q 'тема "news"' log_sub1.txt && echo "OK: sub1 получил news" || echo "FAIL: sub1"
grep -q 'тема "news"' log_sub2.txt && echo "OK: sub2 получил news" || echo "FAIL: sub2"
grep -q 'тема "news"' log_sub3.txt && echo "FAIL: sub3 получил чужую тему" || echo "OK: sub3 без news"

for p in $SUB1 $SUB2 $SUB3 $PUB; do
    if kill -0 $p 2>/dev/null; then
        echo "FAIL: процесс $p ещё жив"; kill -9 $p
    else
        echo "OK: процесс $p завершился"
    fi
done

grep -q "очередь удалена" log_broker.txt && echo "OK: очередь удалена" || echo "FAIL: очередь?"