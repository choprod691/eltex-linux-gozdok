#ifndef PERMISSIONS_H
#define PERMISSIONS_H

#define PERMISSION_SYMBOLIC_SIZE 10 /* 9 символов + '\0'. */
#define PERMISSION_BINARY_SIZE 12   /* 9 битов + 2 пробела + '\0'. */

// разбирает строку (755 или rwxr-xr--)
int permissions_parse(const char *text, unsigned int *mode);

// получает права через stat (при ошибке "-1")
int permissions_from_file(const char *path, unsigned int *mode);

// применяет к маске команду (u+x, g-w, a=r, ug+rw)
int permissions_modify(unsigned int *mode, const char *command);

// переводит маску в строки (rwxr-xr-- и 111 101 100)
void permissions_to_symbolic(unsigned int mode, char output[]);
void permissions_to_binary(unsigned int mode, char output[]);

#endif
