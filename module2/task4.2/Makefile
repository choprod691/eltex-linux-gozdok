CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -g

TARGET = queue_demo
OBJECTS = main.o priority_queue.o

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CC) $(CFLAGS) $(OBJECTS) -o $(TARGET)

main.o: main.c priority_queue.h
	$(CC) $(CFLAGS) -c main.c -o main.o

priority_queue.o: priority_queue.c priority_queue.h
	$(CC) $(CFLAGS) -c priority_queue.c -o priority_queue.o

clean:
	rm -f $(OBJECTS) $(TARGET)

.PHONY: all clean