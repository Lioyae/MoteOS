#ifndef MOTE_PORT_H
#define MOTE_PORT_H
#include <stdint.h>
#define MOTE_MAX_CYCLES 16777216u
#ifndef MOTE_VECTOR
#define MOTE_VECTOR
#endif
#define SYSTICK_REG(n) (*(volatile uint32_t *)(0xe000e010u + (n)))
#define SYSTICK_CTRL SYSTICK_REG(0)
#define SYSTICK_LOAD SYSTICK_REG(4)
#define SYSTICK_VAL SYSTICK_REG(8)
#define SCB_ICSR SYSTICK_REG(0xcf4)

static inline uint32_t irq_save(void)
{
    uint32_t key;
    __asm__ volatile("mrs %0, primask\n cpsid i" : "=r"(key) : : "memory");
    return key;
}

static inline void irq_restore(uint32_t key)
{
    __asm__ volatile("msr primask, %0" : : "r"(key) : "memory");
}

static inline void timer_stop(void)
{
    /* 写 CTRL 不消费 COUNTFLAG。保留时钟选择位。 */
    SYSTICK_CTRL = 4;
}

static inline void timer_clear(void)
{
    SCB_ICSR = 1u << 25;
}

static inline void timer_start(uint32_t cycles)
{
    SYSTICK_LOAD = cycles - 1;
    SYSTICK_VAL = 0;
    SYSTICK_CTRL = 7;
}

static inline bool timer_wrap(void)
{
    return (SYSTICK_CTRL & (1u << 16)) != 0;
}

static inline uint32_t timer_position(uint32_t span)
{
    uint32_t val = SYSTICK_VAL;
    return val ? span - val : 0;
}

static inline void timer_wait(void)
{
    __asm__ volatile("dsb\n wfi\n isb" ::: "memory");
}
#endif
