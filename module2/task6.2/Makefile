CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -g

TARGET = phone_book
LIBRARY = libcontacts.so

all: $(TARGET)

# динамическая библиотека содержит реализацию телефонной книги
$(LIBRARY): contacts.o
	$(CC) -shared contacts.o -o $(LIBRARY)

$(TARGET): main.o $(LIBRARY)
	$(CC) $(CFLAGS) main.o -L. -lcontacts -o $(TARGET)

main.o: main.c contacts.h
	$(CC) $(CFLAGS) -c main.c -o main.o

# -fPIC нужен для кода, который помещён в динамическую библиотеку
contacts.o: contacts.c contacts.h
	$(CC) $(CFLAGS) -fPIC -c contacts.c -o contacts.o

# динамический загрузчик ищет libcontacts.so в текущем каталоге
run: $(TARGET)
	LD_LIBRARY_PATH=.:$$LD_LIBRARY_PATH ./$(TARGET)

clean:
	rm -f main.o contacts.o $(LIBRARY) $(TARGET)

.PHONY: all run clean