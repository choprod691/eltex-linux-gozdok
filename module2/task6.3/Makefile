CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -g

TARGET = calculator
PLUGIN_NAMES = add subtract multiply divide
PLUGIN_OBJECTS = $(PLUGIN_NAMES:%=plugins/%.o)
PLUGIN_LIBRARIES = $(PLUGIN_NAMES:%=plugins/%.so)

all: $(TARGET) $(PLUGIN_LIBRARIES)

$(TARGET): main.o plugin_loader.o
	$(CC) $(CFLAGS) main.o plugin_loader.o -o $(TARGET) -ldl

main.o: main.c plugin_loader.h operation.h
	$(CC) $(CFLAGS) -c main.c -o main.o

plugin_loader.o: plugin_loader.c plugin_loader.h operation.h
	$(CC) $(CFLAGS) -c plugin_loader.c -o plugin_loader.o

plugins/%.o: plugins/%.c operation.h
	$(CC) $(CFLAGS) -fPIC -c $< -o $@

plugins/%.so: plugins/%.o
	$(CC) -shared $< -o $@

run: all
	./$(TARGET) plugins

clean:
	rm -f main.o plugin_loader.o $(TARGET) $(PLUGIN_OBJECTS) $(PLUGIN_LIBRARIES)

.PHONY: all run clean