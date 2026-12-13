CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -g

TARGET = network_simulator
OBJECTS = main.o ipv4.o

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CC) $(CFLAGS) $(OBJECTS) -o $(TARGET)

main.o: main.c ipv4.h
	$(CC) $(CFLAGS) -c main.c -o main.o

ipv4.o: ipv4.c ipv4.h
	$(CC) $(CFLAGS) -c ipv4.c -o ipv4.o

clean:
	rm -f $(OBJECTS) $(TARGET)

.PHONY: all clean