#include "../operation.h"

int calculate(double a, double b, double *result) {
    if (result == NULL || b == 0.0) {
        return -1;
    }

    *result = a / b;
    return 0;
}
