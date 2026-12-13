CC = gcc
CFLAGS = -Wall -Wextra -Wpedantic -std=gnu11 -g -O2
LDLIBS = -lrt

.PHONY: all clean test

all: taxi2

taxi2: taxi2.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

test: all
	./test.sh

clean:
	rm -f taxi2