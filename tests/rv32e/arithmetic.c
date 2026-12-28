/* SPDX-License-Identifier: Apache-2.0
 * 仅供无 ilp32e multilib 的裸链接样本。板级工程选用配套编译器运行库。
 * 32 位 ABI 输入。除数为零沿用 RISC-V DIVU/REMU 的返回约定。
 */
#include <stdint.h>

uint32_t __mulsi3(uint32_t a, uint32_t b)
{
    uint32_t product = 0;
    while (b) {
        if (b & 1u) {
            product += a;
        }
        b >>= 1;
        a <<= 1;
    }
    return product;
}

static uint32_t quotient(uint32_t n, uint32_t d, uint32_t *rem)
{
    uint32_t q = 0, r = 0;
    unsigned i;
    for (i = 0; i < 32; ++i) {
        /* r 仅含已读前缀，在第 32 轮移位之前最多有 31 位。 */
        r = (r << 1) | (n >> 31);
        n <<= 1;
        q <<= 1;
        if (r >= d) {
            r -= d;
            ++q;
        }
    }
    *rem = r;
    return q;
}

uint32_t __udivsi3(uint32_t n, uint32_t d)
{
    uint32_t rem;
    return quotient(n, d, &rem);
}

uint32_t __umodsi3(uint32_t n, uint32_t d)
{
    uint32_t rem;
    (void)quotient(n, d, &rem);
    return rem;
}
