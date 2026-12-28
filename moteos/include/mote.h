#ifndef MOTE_H
#define MOTE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "mote_config.h"

typedef struct mote mote_t;
typedef enum {
    MOTE_OK, MOTE_EMPTY, MOTE_PARAM, MOTE_FULL, MOTE_NOT_FOUND,
    MOTE_BUSY, MOTE_TOO_SMALL, MOTE_CORRUPT
} mote_status_t;
typedef enum { MOTE_RETRY, MOTE_DROP, MOTE_LATEST } mote_policy_t;
typedef struct { bool valid; uint32_t ms; } mote_due_t;
typedef void (*mote_handler_t)(mote_t *, uint16_t id, void *arg, void *ctx);
typedef void (*mote_hook_t)(mote_t *, uint32_t total, uint32_t batch,
                            uint16_t last, void *ctx);
#if MOTE_MAIL
typedef struct {
    uint8_t *data, *lengths;
    size_t bytes, entries;
    uint16_t depth, width;
    uint8_t head, count;
} mote_box_t;
#define MOTE_ENTRY(fn, ctx) {fn, ctx, NULL}
#else
#define MOTE_ENTRY(fn, ctx) {fn, ctx}
#endif
typedef struct {
    mote_handler_t handler;
    void *ctx;
#if MOTE_MAIL
    mote_box_t *box;
#endif
} mote_entry_t;

/* 表和借用参数由应用持有。初始化和再次初始化均要求实例静止。 */
mote_status_t mote_init(mote_t *, const mote_entry_t *, uint16_t count, uint32_t initial_ms);
mote_status_t mote_post(mote_t *, uint16_t id, void *arg);
mote_status_t mote_replace(mote_t *, uint16_t id, void *arg);
mote_status_t mote_hook(mote_t *, mote_hook_t, void *ctx);
mote_status_t mote_drops(mote_t *, uint32_t *total);
mote_status_t mote_now(mote_t *, uint32_t *ms);
mote_status_t mote_next(mote_t *, mote_due_t *remaining);

/* ISR 仅可用 once/cancel 修改单次计划。周期从首次截止起保持相位。 */
mote_status_t mote_once(mote_t *, uint16_t slot, uint16_t id, void *arg,
                        uint32_t ms, mote_policy_t policy);
mote_status_t mote_every(mote_t *, uint16_t slot, uint16_t id, void *arg,
                         uint32_t ms, mote_policy_t policy);
mote_status_t mote_restart(mote_t *, uint16_t slot, uint32_t ms);
mote_status_t mote_cancel(mote_t *, uint16_t slot);
mote_status_t mote_stop(mote_t *, uint16_t slot);
#if MOTE_MAIL
mote_status_t mote_send(mote_t *, uint16_t id, const void *src, size_t len);
mote_status_t mote_receive(mote_t *, uint16_t id, void *dst, size_t capacity, uint8_t *len);
#endif
mote_status_t mote_poll(mote_t *);
mote_status_t mote_sleep(mote_t *);
mote_status_t mote_loop(mote_t *);
#endif
