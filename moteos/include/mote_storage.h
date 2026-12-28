#ifndef MOTE_STORAGE_H
#define MOTE_STORAGE_H
#include "mote.h"

/* 仅用于静态分配。布局随工程配置变化。 */
typedef struct { void *arg; uint16_t id; } mote_event_t;
typedef struct {
    uint32_t due, period;
    void *arg;
    uint16_t id;
    uint8_t policy, active;
} mote_slot_t;
struct mote {
    const mote_entry_t *table;
    mote_hook_t hook;
    void *hook_ctx;
    uint32_t now, total, batch;
    uint16_t size, last;
    uint8_t head, count, pending, driving;
#if MOTE_MAIL
    mote_box_t *receiving;
    bool fault;
#endif
    struct {
        uint32_t span, position, fraction;
    } clock;
    mote_event_t queue[MOTE_QUEUE];
    mote_slot_t slots[MOTE_SLOTS];
};
#endif
