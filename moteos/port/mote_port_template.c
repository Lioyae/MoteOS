/* 自定义端口示意。板级提供 mote_port.h，声明下列 board_* 函数。 */
#include "mote_hal.h"
#include "mote_port.h"

uint32_t mote_lock(mote_t *m)
{
    (void)m;
    return board_save_and_mask();
}

void mote_unlock(mote_t *m, uint32_t saved)
{
    (void)m;
    board_restore(saved);
}

void mote_sync(mote_t *m)
{
    /* 连续 1 kHz 计数器，板级在启动时记录 position，维护中断避免漏圈。 */
    uint32_t current = board_ms();
    m->now += current - m->clock.position;
    m->clock.position = current;
}

void mote_wait(mote_t *m, uint32_t remaining)
{
    /* 在锁内验证并等待，提前唤醒后仍持锁。 */
    board_wait_locked(remaining);
    mote_sync(m);
}

#if MOTE_ASSERT
void mote_assert_fail(void)
{
    board_panic();
}
#endif
