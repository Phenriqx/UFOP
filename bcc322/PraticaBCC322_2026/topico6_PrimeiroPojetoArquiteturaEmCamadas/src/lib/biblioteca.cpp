#include <iostream>

#include "biblioteca.hpp"

long unsigned int fat(int n) {
    long unsigned int result = 1;

    for (int i = 1; i <= n; i++)
        result = result * i;

    return result;
}
