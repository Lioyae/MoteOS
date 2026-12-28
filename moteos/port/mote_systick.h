#ifndef MOTE_SYSTICK_H
#define MOTE_SYSTICK_H
#include "mote.h"

/* 启停必须在板级关闭所有生产源时进行。每个物理 SysTick 只绑定一个实例。 */
mote_status_t mote_bind(mote_t *);
void mote_unbind(void);
void mote_systick_irq(void);
#endif
