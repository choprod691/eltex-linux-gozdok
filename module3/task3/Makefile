CC = gcc
CFLAGS = -Wall -Wextra -std=gnu11 -g
LDLIBS = -lrt

practice3: practice3.c
	$(CC) $(CFLAGS) -o practice3 practice3.c $(LDLIBS)

clean:
	rm -f practice3 log_*.txt

.PHONY: clean