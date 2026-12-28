#include <stdlib.h>
#include <stdint.h>

uint32_t __mulsi3(uint32_t, uint32_t);
uint32_t __udivsi3(uint32_t, uint32_t);
uint32_t __umodsi3(uint32_t, uint32_t);

int main(void)
{
    uint32_t n = UINT32_MAX;
    unsigned i;
    for (i = 0; i < 10000; ++i) {
        uint32_t d = i < 256 ? i : n ^ (n >> 4);
        if (__mulsi3(n, d) != n * d ||
            __udivsi3(n, d) != (d ? n / d : UINT32_MAX) ||
            __umodsi3(n, d) != (d ? n % d : n)) {
            return EXIT_FAILURE;
        }
        n = n * 1664525u + 1013904223u;
    }
    return EXIT_SUCCESS;
}
