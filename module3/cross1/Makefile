CC = gcc
CFLAGS = -Wall -Wextra -Wpedantic -std=gnu11 -g -O2

COMMON = raw_echo1.o

.PHONY: all clean test

all: server1 client1

server1: server1.o $(COMMON)
	$(CC) $(CFLAGS) -o $@ $^

client1: client1.o $(COMMON)
	$(CC) $(CFLAGS) -o $@ $^

server1.o: server1.c raw_echo1.h
raw_echo1.o: raw_echo1.c raw_echo1.h
client1.o: client1.c raw_echo1.h

test: all
	sudo ./test.sh

clean:
	rm -f server1 client1 *.o