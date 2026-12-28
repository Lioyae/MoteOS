/* SPDX-License-Identifier: Apache-2.0 */
#include "mote_hal.h"
#include "mote_systick.h"

#ifndef MOTE_HZ
#error "Define MOTE_HZ to the counter frequency"
#endif
#define CYCLES (MOTE_HZ / 1000u)
#if MOTE_HZ > 0xffffffffu || MOTE_HZ % 1000u || CYCLES < 2 || CYCLES > MOTE_MAX_CYCLES
#error "Invalid counter frequency"
#endif
#ifndef MOTE_VECTOR_ENABLE
#define MOTE_VECTOR_ENABLE 1
#endif
#if MOTE_VECTOR_ENABLE != 0 && MOTE_VECTOR_ENABLE != 1
#error "MOTE_VECTOR_ENABLE must be 0 or 1"
#endif

/* 唯一物理向量的路由。计时状态全部属于实例。 */
static mote_t *owner;

uint32_t mote_lock(mote_t *m)
{
    (void)m;
    return irq_save();
}

void mote_unlock(mote_t *m, uint32_t saved)
{
    (void)m;
    irq_restore(saved);
}

void mote_sync(mote_t *m)
{
    uint32_t pos, elapsed, span = m->clock.span;
    bool wrapped;
    if (!span) {
        return;
    }
    wrapped = timer_wrap();
    pos = timer_position(span);
    /* 第二次读跨界时丢弃旧位置。每个服务窗口至多一次匹配。 */
    if (timer_wrap()) {
        wrapped = true;
        pos = timer_position(span);
    }
    elapsed = pos - m->clock.position;
    if (wrapped) {
        elapsed += span;
    }
    m->clock.position = pos;
    elapsed += m->clock.fraction;
    m->now += elapsed / CYCLES;
    m->clock.fraction = elapsed % CYCLES;
}

static void arm(mote_t *m, uint32_t cycles)
{
    timer_clear();
    m->clock.span = cycles;
    m->clock.position = 0;
    timer_start(cycles);
}

mote_status_t mote_bind(mote_t *m)
{
    uint32_t saved;
    if (!m) {
        return MOTE_PARAM;
    }
    saved = irq_save();
    if (owner) {
        irq_restore(saved);
        return MOTE_BUSY;
    }
    owner = m;
    timer_stop();
    arm(m, CYCLES);
    irq_restore(saved);
    return MOTE_OK;
}

void mote_unbind(void)
{
    uint32_t saved = irq_save();
    if (owner) {
        timer_stop();
        mote_sync(owner);
        timer_clear();
        owner->clock.span = 0;
        owner = NULL;
    }
    irq_restore(saved);
}

void mote_systick_irq(void)
{
    uint32_t saved = irq_save();
    if (owner) {
        mote_sync(owner);
    }
    irq_restore(saved);
}

#if MOTE_VECTOR_ENABLE
void MOTE_VECTOR SysTick_Handler(void)
{
    mote_systick_irq();
}
#endif

#if MOTE_TICKLESS
/* 两次采样之间允许跨一次边界，另给旧余数预留空间。 */
#define SAFE_LIMIT ((UINT32_MAX - CYCLES) / 2u)
#define LIMIT (MOTE_MAX_CYCLES < SAFE_LIMIT ? MOTE_MAX_CYCLES : SAFE_LIMIT)
#define CAP (LIMIT / CYCLES)

static bool rearm(mote_t *m, uint32_t ms)
{
    uint32_t before = m->now;
    uint32_t cycles;
    timer_stop();
    mote_sync(m);
    if (m->now != before) {
        /* 已过毫秒边界，交还前台重新判定。 */
        ms = 1;
    }
    cycles = ms * CYCLES - m->clock.fraction;
    arm(m, cycles < 2 ? CYCLES : cycles);
    return cycles >= 2 && m->now == before;
}
#endif

void mote_wait(mote_t *m, uint32_t remaining)
{
    if (!m->clock.span) {
        return;
    }
#if MOTE_TICKLESS
    if (rearm(m, remaining > CAP ? CAP : remaining)) {
        timer_wait();
    }
    rearm(m, 1);
#else
    (void)remaining;
    timer_wait();
    mote_sync(m);
#endif
}

#if MOTE_ASSERT
__attribute__((weak)) void mote_assert_fail(void)
{
    for (;;) { }
}
#endif
