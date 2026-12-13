CC = gcc
CFLAGS = -Wall -Wextra -std=gnu11 -g
LDLIBS = -lrt

practice6: practice6.c
	$(CC) $(CFLAGS) -o practice6 practice6.c $(LDLIBS)

clean:
	rm -f practice6 log_*.txt

.PHONY: clean