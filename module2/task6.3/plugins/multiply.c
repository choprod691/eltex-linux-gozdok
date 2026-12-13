#include "../operation.h"

int calculate(double a, double b, double *result) {
    if (result == NULL) {
        return -1;
    }

    *result = a * b;
    return 0;
}
