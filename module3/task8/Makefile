CC = gcc
CFLAGS = -Wall -Wextra -std=gnu11 -g
LDLIBS = -lrt

practice8: practice8.c
	$(CC) $(CFLAGS) -o practice8 practice8.c $(LDLIBS)

clean:
	rm -f practice8 log_*.txt

.PHONY: clean