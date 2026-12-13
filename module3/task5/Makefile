CC = gcc
CFLAGS = -Wall -Wextra -std=gnu11 -g
LDLIBS = -lrt -pthread

practice5: practice5.c
	$(CC) $(CFLAGS) -o practice5 practice5.c $(LDLIBS)

clean:
	rm -f practice5 log_*.txt

.PHONY: clean