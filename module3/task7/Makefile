CC = gcc
CFLAGS = -Wall -Wextra -std=gnu11 -g

all: server7 client7

server7: server7.c protocol7.h
	$(CC) $(CFLAGS) -o server7 server7.c

client7: client7.c protocol7.h
	$(CC) $(CFLAGS) -o client7 client7.c

clean:
	rm -f server7 client7 log_*.txt received_*

.PHONY: all clean