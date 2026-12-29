#ifndef MOTE_PORT_H
#define MOTE_PORT_H
#ifndef MOTE_CH32_HEADER
#define MOTE_CH32_HEADER <ch32v00x.h>
#endif
#include MOTE_CH32_HEADER
#define MOTE_MAX_CYCLES UINT32_MAX
#ifndef MOTE_VECTOR
#define MOTE_VECTOR __attribute__((interrupt("machine")))
#endif

static inline uint32_t irq_save(void)
{
    uint32_t old;
    __asm__ volatile("csrrc %0, mstatus, %1\n fence.i" : "=r"(old) : "r"(0x88) : "memory");
    return (old & 0x08u) ? 0u : (0x08u | (old & 0x80u));
}

static inline void irq_restore(uint32_t key)
{
    uint32_t bits = key ? (key & 0x80u) : 0x88u;
    __asm__ volatile("csrs mstatus, %0" : : "r"(bits) : "memory");
}

static inline void timer_stop(void)
{
    SysTick->CTLR = 0;
}

static inline void timer_clear(void)
{
    SysTick->SR = 0;
    NVIC_ClearPendingIRQ(SysTick_IRQn);
}

static inline void timer_start(uint32_t cycles)
{
    SysTick->CNT = 0;
    SysTick->CMP = cycles - 1;
    SysTick->CTLR = 15;
}

static inline bool timer_wrap(void)
{
    if (!(SysTick->SR & 1u)) {
        return false;
    }
    SysTick->SR = 0;
    return true;
}

static inline uint32_t timer_position(uint32_t span)
{
    (void)span;
    return (uint32_t)SysTick->CNT;
}

static inline void timer_wait(void)
{
#ifdef _WFE_
    /* V003 浅睡：使能 pending 转事件，持锁仅等一次。旧事件最多造成早醒。
     * 保持中断屏蔽直到重算时基，避免 SDK 双 WFE 清掉刚到达的事件。 */
    uint32_t saved = NVIC->SCTLR;
    if (!(saved & (1u << 2))) {
        NVIC->SCTLR = saved | (1u << 4);
        WFItoWFE();
        _WFE_();
        NVIC->SCTLR = saved;
    }
#else
    __WFI();
    (void)irq_save();
#endif
}
#endif
