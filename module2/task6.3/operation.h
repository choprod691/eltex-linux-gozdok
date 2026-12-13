#ifndef OPERATION_H
#define OPERATION_H

#include <stddef.h>

// каждая библиотека экспортирует функцию с этим именем
#define OPERATION_SYMBOL "calculate"

// "0" - успех, "-1" - операцию нельзя выполнить
typedef int (*BinaryOperation)(double a, double b, double *result);

#endif
