CC = gcc
AR = ar
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -g

TARGET = phone_book
LIBRARY = libcontacts.a

all: $(TARGET)

# статическая библиотека содержит реализацию телефонной книги
$(LIBRARY): contacts.o
	$(AR) rcs $(LIBRARY) contacts.o

# main.o указывается перед библиотекой, чтобы компоновщик нашёл все функции
$(TARGET): main.o $(LIBRARY)
	$(CC) $(CFLAGS) main.o -L. -lcontacts -o $(TARGET)

main.o: main.c contacts.h
	$(CC) $(CFLAGS) -c main.c -o main.o

contacts.o: contacts.c contacts.h
	$(CC) $(CFLAGS) -c contacts.c -o contacts.o

clean:
	rm -f main.o contacts.o $(LIBRARY) $(TARGET)

.PHONY: all clean