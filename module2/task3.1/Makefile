CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -g

TARGET = permissions
OBJECTS = main.o permissions.o

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CC) $(CFLAGS) $(OBJECTS) -o $(TARGET)

main.o: main.c permissions.h
	$(CC) $(CFLAGS) -c main.c -o main.o

permissions.o: permissions.c permissions.h
	$(CC) $(CFLAGS) -c permissions.c -o permissions.o

clean:
	rm -f $(OBJECTS) $(TARGET)

.PHONY: all clean