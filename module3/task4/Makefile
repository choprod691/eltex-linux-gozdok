CC = gcc
CFLAGS = -Wall -Wextra -std=gnu11 -g
LDLIBS = -lrt

practice4: practice4.c
	$(CC) $(CFLAGS) -o practice4 practice4.c $(LDLIBS)

clean:
	rm -f practice4 log_*.txt

.PHONY: clean