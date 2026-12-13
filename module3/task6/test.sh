#!/bin/bash
# тест practice6: JOIN, обмен сообщениями, LEAVE

rm -f log_*.txt

( sleep 1;   echo "ЗДАРОВА ПАЦАНЫ, ТЕСТИРУЕМ ЧАТЕК"; sleep 2; echo "/quit" ) | ./practice6 > log_a.txt 2>&1 &
A=$!
sleep 0.3
( sleep 1.5; echo "ЧАТЕК РАБОТАЕТ, ВАР-БОСС БУИТ ДАВОЛЕН"; sleep 2; echo "/quit" ) | ./practice6 > log_b.txt 2>&1 &
B=$!
sleep 0.3
( sleep 4.5; echo "/quit" ) | ./practice6 > log_c.txt 2>&1 &
C=$!

wait $A $B $C

echo "Проверки"
grep -q "ЧАТЕК РАБОТАЕТ, ВАР-БОСС БУИТ ДАВОЛЕН" log_a.txt && echo "OK: A получил сообщение B" || echo "FAIL: A<-B"
grep -q "ЗДАРОВА ПАЦАНЫ, ТЕСТИРУЕМ ЧАТ" log_b.txt && echo "OK: B получил сообщение A" || echo "FAIL: B<-A"
grep -q "появился в сети" log_c.txt && echo "OK: C видел JOIN" || echo "FAIL: C без JOIN"
grep -q "ЗДАРОВА ПАЦАНЫ, ТЕСТИРУЕМ ЧАТ" log_c.txt && echo "OK: C видел сообщения" || echo "FAIL: C без сообщений"
grep -q "вышел из сети" log_c.txt && echo "OK: C видел LEAVE" || echo "FAIL: C без LEAVE"
grep -q "ЗДАРОВА ПАЦАНЫ, ТЕСТИРУЕМ ЧАТ" log_a.txt && echo "FAIL: A показал своё собственное сообщение" \
                                 || echo "OK: свои сообщения не дублируются"