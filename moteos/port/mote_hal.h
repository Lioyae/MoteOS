#ifndef MOTE_HAL_H
#define MOTE_HAL_H
#include "mote_storage.h"
#include "mote_port.h"

/* 每次进入返回旧屏蔽值。sync/wait 均在锁内，wait 返回时仍持锁。 */
uint32_t mote_lock(mote_t *m);
void mote_unlock(mote_t *m, uint32_t saved);
void mote_sync(mote_t *m);
void mote_wait(mote_t *m, uint32_t remaining);
#if MOTE_ASSERT
void mote_assert_fail(void);
#define CHECK(x) do { if (!(x)) mote_assert_fail(); } while (0)
#else
#define CHECK(x) ((void)0)
#endif
#endif
