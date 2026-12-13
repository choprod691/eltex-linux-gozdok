#!/bin/bash
# тест practice5: производитель + несколько потребителей.

rm -f log_*.txt

echo "Потребитель без производителя"
./practice5 -c
echo

echo "Производитель и второй производитель (отказ)"
./practice5 -p > log_prod.txt 2>&1 &
P=$!
sleep 0.3
./practice5 -p
echo

echo "Три потребителя"
./practice5 -c > log_c1.txt 2>&1 &
C1=$!
./practice5 -c > log_c2.txt 2>&1 &
C2=$!
./practice5 -c > log_c3.txt 2>&1 &
C3=$!

echo "Ждём завершения производителя..."
wait $P
sleep 2

echo
echo "Проверки"
BLOCKS=$(grep -c "блок по смещению" log_prod.txt)
TAKEN=$(cat log_c1.txt log_c2.txt log_c3.txt | grep -c "набор из")
echo "Сгенерировано наборов: $BLOCKS, обработано: $TAKEN"
[ "$BLOCKS" -eq "$TAKEN" ] && echo "OK: каждый набор обработан ровно один раз" \
                           || echo "FAIL: количество не совпадает"

for c in $C1 $C2 $C3; do
    if kill -0 $c 2>/dev/null; then
        echo "FAIL: потребитель $c ещё жив"; kill -9 $c
    else
        echo "OK: потребитель $c завершился"
    fi
done

if [ ! -e /dev/shm/practice5_shm ] && [ ! -e /dev/shm/practice5_sem ]; then
    echo "OK: объекты удалены из /dev/shm"
else
    echo "FAIL: остались объекты:"; ls /dev/shm
fi