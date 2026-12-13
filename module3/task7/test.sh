#!/bin/bash
# Проверка server7/client7: чат, JOIN/LEAVE, пересылка файла.

rm -f log_*.txt received_*
echo "ОЧИНЬ ВАЖНЫИ ФАЙЛ! ПОСЛЕ ПРАЧТЕНИЯ УДАЛИТЬ" > sample.txt

./server7 > log_server.txt 2>&1 &
S=$!
sleep 0.3

( sleep 1; echo "ТЕСТИРУЕМ ЧАТЕК С TCP-СОКЕТАМИ"; sleep 1; echo "/file sample.txt"; sleep 2; echo "/quit" ) \
  | ./client7 > log_a.txt 2>&1 &
A=$!
sleep 0.3
( sleep 1.5; echo "РАБОТАИТ, БОСС ВСЁ ЕЩЁ ДАВОЛЕН"; sleep 3; echo "/quit" ) | ./client7 > log_b.txt 2>&1 &
B=$!
sleep 0.3
( sleep 5; echo "/quit" ) | ./client7 > log_c.txt 2>&1 &
C=$!

wait $A $B $C
kill -INT $S 2>/dev/null
sleep 0.3

echo "Проверки"
grep -q "РАБОТАИТ, БОСС ВСЁ ЕЩЁ ДАВОЛЕН" log_a.txt && echo "OK: A<-B" || echo "FAIL: A<-B"
grep -q "ТЕСТИРУЕМ ЧАТЕК С TCP-СОКЕТАМИ" log_b.txt && echo "OK: B<-A" || echo "FAIL: B<-A"
grep -q "появился в сети" log_c.txt && echo "OK: C видел JOIN" || echo "FAIL: JOIN"
grep -q "прислал файл" log_c.txt && echo "OK: C получил файл" || echo "FAIL: файл не доставлен"
cmp -s sample.txt received_sample.txt && echo "OK: содержимое файла совпадает" \
                                       || echo "FAIL: файл отличается"
grep -q "вышел из сети" log_c.txt && echo "OK: C видел LEAVE" || echo "FAIL: LEAVE"