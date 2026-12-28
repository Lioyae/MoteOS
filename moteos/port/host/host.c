#include <stdlib.h>
#include "mote_hal.h"
#include "mote_port.h"

mote_host_t mote_host;

uint32_t mote_lock(mote_t *m)
{
    uint32_t saved = mote_host.mask;
    (void)m;
    mote_host.mask = 1;
    return saved;
}

void mote_unlock(mote_t *m, uint32_t saved)
{
    mote_host.mask = saved;
    if (!saved && ++mote_host.unlocks == mote_host.at && mote_host.pending) {
        void (*irq)(mote_t *) = mote_host.pending;
        mote_host.pending = NULL;
        irq(m);
    }
}

void mote_sync(mote_t *m)
{
    (void)m;
}

void mote_advance(mote_t *m, uint32_t ms)
{
    uint32_t saved = mote_lock(m);
    m->now += ms;
    mote_unlock(m, saved);
}

void mote_wait(mote_t *m, uint32_t remaining)
{
    mote_host.sleeps++;
    mote_host.alarm = remaining;
    if (mote_host.wake) {
        mote_host.wake(m);
    }
}

#if MOTE_ASSERT
void mote_assert_fail(void)
{
    abort();
}
#endif
