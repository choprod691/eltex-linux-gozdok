#!/bin/bash
# тест practice4: производитель + несколько потребителей

rm -f log_*.txt

echo "Потребитель без производителя"
./practice4 -c
echo

echo "Производитель и второй производитель (должен отказаться)"
./practice4 -p > log_prod.txt 2>&1 &
P=$!
sleep 0.3
./practice4 -p
echo

echo "Три потребителя"
./practice4 -c > log_c1.txt 2>&1 &
C1=$!
./practice4 -c > log_c2.txt 2>&1 &
C2=$!
./practice4 -c > log_c3.txt 2>&1 &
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

grep -q "память и семафор удалены" log_prod.txt && echo "OK: IPC удалены" || echo "FAIL: IPC?"