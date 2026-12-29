/* 参考时钟按累计周期计算；HAL 独立维护可读清的硬件标志。 */
#include <stdio.h>
#include <stdlib.h>
#include "mote_systick.h"
#include "mote_storage.h"

#define T(x) do { if (!(x)) { fprintf(stderr, "%d: %s\n", __LINE__, #x); abort(); } } while (0)
#define C (MOTE_HZ / 1000u)
static mote_t m;
static uint32_t pos, span, mask, advance_on_read, wake, expected;
static uint64_t cycles;
static bool flag, running, isr_first, overrun;

uint32_t irq_save(void)
{
    uint32_t saved = mask;
    mask = 1;
    return saved;
}

void irq_restore(uint32_t saved)
{
    mask = saved;
}

static void advance(uint32_t delta)
{
    T(running);
    cycles += delta;
    pos += delta;
    while (pos >= span) {
        pos -= span;
        if (flag) {
            overrun = true;
        }
        flag = true;
    }
}

void timer_start(uint32_t period)
{
    T(mask && !running && period >= 2 && period <= 16777216);
    span = period;
    pos = 0;
    running = true;
}

void timer_stop(void)
{
    T(mask);
    running = false;
}

void timer_clear(void)
{
    flag = false;
}

bool timer_wrap(void)
{
    bool old = flag;
    flag = false;
    return old;
}

uint32_t timer_position(uint32_t period)
{
    uint32_t old = pos;
    T(period == span && mask);
    if (advance_on_read) {
        advance(advance_on_read);
        advance_on_read = 0;
    }
    return old;
}

static void compare(void)
{
    uint32_t now;
    T(mote_now(&m, &now) == MOTE_OK);
    T(now == (uint32_t)(cycles / C));
    T(m.clock.fraction == cycles % C);
}

static void event(mote_t *os, uint16_t id, void *arg, void *ctx)
{
    (void)os;
    (void)id;
    (void)arg;
    (void)ctx;
}

void timer_wait(void)
{
    T(mask && span == expected);
    advance(wake);
    if (isr_first) {
        mask = 0;
        mote_systick_irq();
        compare();
        T(mote_post(&m, 0, NULL) == MOTE_OK);
        mask = 1;
    }
}

int main(void)
{
    static const mote_entry_t table[] = {MOTE_ENTRY(event, NULL)};
    unsigned i;
    T(mote_init(&m, table, 1, 0) == MOTE_OK);
    T(mote_bind(&m) == MOTE_OK && mote_bind(&m) == MOTE_BUSY);
    advance(600 * (C / 1000));
    compare();
    compare();
    advance_on_read = 650 * (C / 1000);
    compare();
    mote_systick_irq();
    compare();
    T(mote_once(&m, 0, 0, NULL, 10, MOTE_DROP) == MOTE_OK);
    expected = 10 * C - C / 4;
    wake = 3 * C;
    T(mote_sleep(&m) == MOTE_OK);
    compare();
    T(span == C);
    expected = 7 * C - C / 4;
    isr_first = true;
    wake = expected;
    T(mote_sleep(&m) == MOTE_OK);
    T(!mask && span == C);
    compare();
    mote_systick_irq();
    compare();
    T(mote_sleep(&m) == MOTE_BUSY);
    T(mote_poll(&m) == MOTE_OK && mote_poll(&m) == MOTE_OK);
    isr_first = false;
    T(mote_once(&m, 0, 0, NULL, 350, MOTE_DROP) == MOTE_OK);
    expected = wake = 349 * C;
    T(mote_sleep(&m) == MOTE_OK);
    compare();
    expected = C;
    wake = 0;
    T(mote_sleep(&m) == MOTE_OK);
    compare();
    wake = C;
    T(mote_sleep(&m) == MOTE_OK);
    compare();
    T(mote_poll(&m) == MOTE_OK);

    T(mote_once(&m, 0, 0, NULL, 10, MOTE_DROP) == MOTE_OK);
    expected = 10 * C;
    wake = 2 * C - 3;
    T(mote_sleep(&m) == MOTE_OK);
    T(span == C);
    compare();
    T(m.clock.fraction == C - 3);
    advance(C);
    mote_systick_irq();
    compare();
    T(mote_cancel(&m, 0) == MOTE_OK);

    for (i = 0; i < 4000; ++i) {
        advance((i * 7919u) % span);
        compare();
        expected = 349 * C - (uint32_t)(cycles % C);
        wake = (i * 8011u) % expected;
        T(mote_sleep(&m) == MOTE_OK);
        T(span == C);
        compare();
        if (i % 3 == 0) {
            mote_systick_irq();
            compare();
        }
    }
    T(!overrun);
    /* 外部 IRQ 先执行、过期的向量随后到达。 */
    mote_systick_irq();
    compare();
    advance(2 * span);
    T(overrun);
    mote_unbind();
    T(!running && !m.clock.span && !mask);
    puts("clock model OK");
    return 0;
}
