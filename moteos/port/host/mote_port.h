#ifndef MOTE_PORT_H
#define MOTE_PORT_H
#include "mote.h"

/* 单核模拟器。pending 在最外层开中断时执行一次。 */
typedef struct {
    uint32_t mask, unlocks, at, sleeps, alarm;
    void (*pending)(mote_t *);
    void (*wake)(mote_t *);
} mote_host_t;
extern mote_host_t mote_host;
void mote_advance(mote_t *, uint32_t ms);
#endif
