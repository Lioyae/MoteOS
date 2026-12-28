/* SPDX-License-Identifier: Apache-2.0 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mote_storage.h"
#include "mote_port.h"

#define T(x) do { if (!(x)) { fprintf(stderr, "%d: %s\n", __LINE__, #x); abort(); } } while (0)
#define OK(x) T((x) == MOTE_OK)
static mote_t a, b;
static int args[300], seen[512];
static unsigned calls, reports;
static int action;

static void record(mote_t *m, uint16_t id, void *arg, void *ctx)
{
    T(!mote_host.mask && !ctx && id < 2);
    T(mote_poll(m) == MOTE_BUSY && mote_sleep(m) == MOTE_BUSY);
    seen[calls++] = arg ? *(int *)arg : -1;
    if (action == 1) {
        OK(mote_stop(m, 0));
        OK(mote_post(m, 0, NULL));
    }
}

#if MOTE_MAIL
static uint8_t data[510], lengths[2], payload[255];
static mote_box_t box = { data, lengths, sizeof data, 2, 2, 255, 0, 0 };

static void receive(mote_t *m, uint16_t id, void *arg, void *ctx)
{
    uint8_t out[255], len;
    T(arg == &box && !ctx && !mote_host.mask);
    if (action == 2) {
        return;
    }
    T(mote_receive(m, id, out, 0, &len) == MOTE_TOO_SMALL);
    OK(mote_receive(m, id, out, sizeof out, &len));
    T(len == 1 || len == 255);
    seen[calls++] = out[len - 1];
    T(mote_receive(m, id, out, sizeof out, &len) == MOTE_EMPTY);
}
#endif

static const mote_entry_t table[] = {
    MOTE_ENTRY(record, NULL), MOTE_ENTRY(record, NULL),
    MOTE_ENTRY(NULL, NULL),
#if MOTE_MAIL
    {receive, NULL, &box},
#endif
};

static void reset(uint32_t start)
{
    mote_host = (mote_host_t){0};
    OK(mote_init(&a, table, sizeof table / sizeof *table, start));
    calls = reports = action = 0;
}

static uint32_t drops(void)
{
    uint32_t n;
    OK(mote_drops(&a, &n));
    return n;
}

static void due(uint32_t ms)
{
    mote_due_t d;
    OK(mote_next(&a, &d));
    T(d.valid && d.ms == ms);
}

static void fill(void)
{
    unsigned i;
    for (i = 0; i < MOTE_QUEUE; ++i) {
        OK(mote_post(&a, 0, &args[i]));
    }
}

static void fifo(void)
{
    unsigned i, round;
    reset(0);
    T(mote_post(NULL, 0, NULL) == MOTE_PARAM);
    T(mote_post(&a, 2, NULL) == MOTE_PARAM);
    T(mote_replace(&a, UINT16_MAX, NULL) == MOTE_PARAM);
    for (round = 1; round <= 4; ++round) {
        calls = 0;
        fill();
        OK(mote_replace(&a, 0, &args[270]));
        T(mote_replace(&a, 1, NULL) == MOTE_FULL && drops() == round);
        for (i = 0; i < MOTE_QUEUE; ++i) {
            OK(mote_poll(&a));
            T(seen[i] == (i + 1 == MOTE_QUEUE ? 270 : (int)i));
            if (i == 0) {
                OK(mote_post(&a, 1, NULL));
            }
        }
        OK(mote_poll(&a));
        T(seen[MOTE_QUEUE] == -1 && mote_poll(&a) == MOTE_EMPTY);
    }
#if MOTE_QUEUE >= 3
    calls = 0;
    OK(mote_post(&a, 0, &args[1]));
    OK(mote_post(&a, 1, &args[2]));
    OK(mote_post(&a, 0, &args[3]));
    OK(mote_replace(&a, 0, &args[4]));
    for (i = 0; i < 3; ++i) {
        OK(mote_poll(&a));
    }
    T(seen[0] == 1 && seen[1] == 2 && seen[2] == 4);
#endif
}

static void schedules(void)
{
    mote_due_t d;
    reset(UINT32_MAX - 1);
    OK(mote_next(&a, &d));
    T(!d.valid);
    OK(mote_once(&a, 0, 0, NULL, 1, MOTE_RETRY));
    T(mote_once(&a, 0, 0, NULL, 0, MOTE_DROP) == MOTE_PARAM);
    T(mote_once(&a, 0, 0, NULL, 0x80000000u, MOTE_DROP) == MOTE_PARAM);
    T(mote_once(&a, 0, 0, NULL, 9, (mote_policy_t)3) == MOTE_PARAM);
    T(mote_every(&a, 0, 0, NULL, 9, MOTE_RETRY) == MOTE_PARAM);
    due(1);
    mote_advance(&a, 1);
    due(0);
    OK(mote_poll(&a));
    OK(mote_next(&a, &d));
    T(!d.valid && calls == 1);
    OK(mote_once(&a, 0, 0, NULL, INT32_MAX, MOTE_DROP));
    due(INT32_MAX);
    OK(mote_restart(&a, 0, 1));
    mote_advance(&a, 1);
    OK(mote_cancel(&a, 0));
    T(mote_restart(&a, 0, 1) == MOTE_NOT_FOUND);
    OK(mote_every(&a, 0, 0, NULL, 10, MOTE_DROP));
    T(mote_cancel(&a, 0) == MOTE_BUSY);
    T(mote_once(&a, 0, 0, NULL, 3, MOTE_DROP) == MOTE_BUSY);
    mote_advance(&a, 23);
    OK(mote_poll(&a));
    due(7);
    mote_advance(&a, 100007);
    action = 1;
    OK(mote_poll(&a));
    T(calls == 3);
    action = 0;
    OK(mote_poll(&a));
    T(calls == 4 && mote_poll(&a) == MOTE_EMPTY);

    reset(0);
    fill();
    OK(mote_once(&a, 0, 1, NULL, 1, MOTE_RETRY));
    mote_advance(&a, 1);
    OK(mote_poll(&a));
    due(1);
    (void)mote_poll(&a);
    due(1);
    mote_advance(&a, 1);
    OK(mote_poll(&a));
    while (mote_poll(&a) == MOTE_OK) { }
    T(calls == MOTE_QUEUE + 1 && !drops());
    fill();
    OK(mote_every(&a, 0, 1, NULL, 10, MOTE_DROP));
    mote_advance(&a, 23);
    OK(mote_poll(&a));
    T(drops() == 1);
    due(7);

    reset(0);
    OK(mote_post(&a, 0, NULL));
    OK(mote_once(&a, 0, 0, &args[9], 1, MOTE_LATEST));
    mote_advance(&a, 1);
    OK(mote_poll(&a));
    T(seen[0] == 9 && !drops());
}

static void irq(mote_t *m)
{
    T(!mote_host.mask);
    mote_advance(m, 1);
    OK(mote_once(m, 0, 0, NULL, INT32_MAX, MOTE_DROP));
#if MOTE_SLOTS > 1
    OK(mote_once(m, 1, 0, &args[2], 1, MOTE_DROP));
    mote_advance(m, 1);
#endif
}

static void interleave(void)
{
    uint32_t now;
    reset(0);
    OK(mote_init(&b, table, 2, 55));
    OK(mote_post(&b, 0, NULL));
    OK(mote_once(&b, 0, 0, NULL, 9, MOTE_DROP));
    mote_host.mask = 1;
    OK(mote_once(&a, 0, 0, &args[1], 1, MOTE_DROP));
    T(mote_sleep(&a) == MOTE_BUSY && mote_host.mask);
    mote_host.mask = 0;
    mote_advance(&a, 1);
    mote_host.at = mote_host.unlocks + 2;
    mote_host.pending = irq;
    OK(mote_poll(&a));
    T(seen[0] == 1 && !mote_host.pending);
#if MOTE_SLOTS > 1 && MOTE_QUEUE > 1
    OK(mote_poll(&a));
    T(seen[1] == 2);
#endif
    reset(3);
    OK(mote_now(&b, &now));
    T(now == 55);
    OK(mote_poll(&b));
    T(calls == 1);
    OK(mote_sleep(&b));
    T(mote_host.alarm == 9);
}

#if MOTE_MAIL
static void report(mote_t *m, uint32_t total, uint32_t batch, uint16_t id, void *ctx)
{
    T(!mote_host.mask && ctx == &a && id == 3);
    T(mote_poll(m) == MOTE_BUSY && mote_hook(m, NULL, NULL) == MOTE_BUSY);
    T(batch == 1 && total == reports);
    if (!reports++) {
        T(mote_send(m, 3, payload, 1) == MOTE_FULL);
    }
}

static void mail(void)
{
    uint8_t len;
    mote_entry_t bad[] = {{receive, NULL, &box}, {receive, NULL, &box}};
    reset(0);
    T(mote_send(&a, 0, payload, 1) == MOTE_PARAM);
    T(mote_receive(&a, 0, payload, 1, &len) == MOTE_PARAM);
    T(mote_init(&a, bad, 2, 0) == MOTE_PARAM);
    box.entries = 1;
    T(mote_init(&a, table, 4, 0) == MOTE_PARAM);
    box.entries = 2;
    --box.bytes;
    T(mote_init(&a, table, 4, 0) == MOTE_PARAM);
    ++box.bytes;
    T(mote_send(&a, 3, NULL, 1) == MOTE_PARAM);
    T(mote_send(&a, 3, payload, 0) == MOTE_PARAM);
    T(mote_send(&a, 3, payload, 256) == MOTE_PARAM);
    T(mote_replace(&a, 3, NULL) == MOTE_PARAM);
    T(mote_once(&a, 0, 3, NULL, 1, MOTE_DROP) == MOTE_PARAM);
    T(mote_receive(&a, 3, payload, 1, &len) == MOTE_EMPTY);
    fill();
    T(mote_send(&a, 3, payload, 1) == MOTE_FULL && !box.count);
    reset(0);
    box.head = 2;
    T(mote_send(&a, 3, payload, 1) == MOTE_CORRUPT);
    reset(0);
    payload[254] = 123;
    OK(mote_send(&a, 3, payload, 255));
    payload[254] = 0;
    T(mote_replace(&a, 3, NULL) == MOTE_PARAM);
    OK(mote_poll(&a));
    T(seen[0] == 123 && !box.count);

    /* 第二封与第一封分开通知。短目标重试不丢数据。 */
#if MOTE_QUEUE > 1
    reset(0);
    payload[0] = 7;
    OK(mote_send(&a, 3, payload, 1));
    payload[0] = 8;
    OK(mote_send(&a, 3, payload, 1));
    OK(mote_poll(&a));
    T(box.count == 1 && seen[0] == 7);
    OK(mote_poll(&a));
    T(!box.count && seen[1] == 8);
#endif
    box.depth = 1;
    reset(0);
    OK(mote_send(&a, 3, payload, 1));
    OK(mote_hook(&a, report, &a));
    a.total = UINT32_MAX;
    T(mote_send(&a, 3, payload, 1) == MOTE_FULL);
    OK(mote_poll(&a));
    T(reports == 1 && drops() == 1);
    T(mote_sleep(&a) == MOTE_BUSY);
    OK(mote_poll(&a));
    T(reports == 2);
    box.depth = 2;
#if !MOTE_ASSERT
    OK(mote_send(&a, 3, payload, 1));
    action = 2;
    T(mote_poll(&a) == MOTE_CORRUPT);
    T(mote_post(&a, 0, NULL) == MOTE_CORRUPT);
    T(mote_poll(&a) == MOTE_CORRUPT);
    reset(0);
    T(!box.count);
    OK(mote_send(&a, 3, payload, 1));
    OK(mote_poll(&a));
#endif
}
#endif

static void signal_event(mote_t *m)
{
    T(mote_host.mask);
    OK(mote_post(m, 0, &args[42]));
}

static void deadlines(void)
{
    reset(0);
    mote_host.wake = signal_event;
    OK(mote_sleep(&a));
    T(mote_sleep(&a) == MOTE_BUSY);
    OK(mote_poll(&a));
    T(seen[0] == 42);
    OK(mote_once(&a, 0, 0, NULL, 1, MOTE_DROP));
    mote_advance(&a, 1);
    T(mote_sleep(&a) == MOTE_BUSY);
    OK(mote_cancel(&a, 0));
    OK(mote_once(&a, 0, 0, NULL, 2, MOTE_DROP));
    OK(mote_once(&a, 0, 1, &args[3], 3, MOTE_DROP));
    due(3);
    mote_advance(&a, 3);
    OK(mote_poll(&a));
    T(seen[1] == 3);
#if MOTE_SLOTS >= 4 && MOTE_QUEUE >= 3
    reset(0);
    OK(mote_once(&a, 2, 0, &args[2], 1, MOTE_DROP));
    OK(mote_once(&a, 1, 0, &args[1], 1, MOTE_DROP));
    OK(mote_once(&a, 0, 0, &args[0], 2, MOTE_DROP));
    mote_advance(&a, 9);
    OK(mote_once(&a, 3, 0, NULL, INT32_MAX, MOTE_DROP));
    due(0);
    OK(mote_poll(&a));
    OK(mote_poll(&a));
    OK(mote_poll(&a));
    T(seen[0] == 1 && seen[1] == 2 && seen[2] == 0);
    due(INT32_MAX);
#endif
}

static void overflow(mote_t *m)
{
    T(!mote_host.mask);
    T(mote_post(m, 0, NULL) == MOTE_FULL);
}

static void losses(mote_t *m, uint32_t total, uint32_t batch, uint16_t id, void *ctx)
{
    T(!mote_host.mask && ctx == m && id == 0);
    T(total == 0 && batch == 0);
    ++reports;
}

static void observability(void)
{
    reset(0);
    fill();
    OK(mote_hook(&a, losses, &a));
    a.total = a.batch = UINT32_MAX;
    mote_host.at = mote_host.unlocks + 1;
    mote_host.pending = overflow;
    T(mote_sleep(&a) == MOTE_BUSY);
    T(!reports);
    OK(mote_poll(&a));
    T(reports == 1);
    OK(mote_hook(&a, NULL, NULL));
    reset(0);
    OK(mote_every(&a, 0, 0, NULL, 5, MOTE_LATEST));
    OK(mote_restart(&a, 0, 7));
    mote_advance(&a, 35);
    OK(mote_poll(&a));
    due(7);
    OK(mote_stop(&a, 0));
    T(mote_stop(&a, 0) == MOTE_NOT_FOUND);
}

/* 线性数组作独立 FIFO 参照，ISR 直接插入最外层解锁点。 */
static unsigned count;
static int model[MOTE_QUEUE];
static uint16_t ids[MOTE_QUEUE];

static void produce(mote_t *m, unsigned id, int value, bool replace)
{
    unsigned i = count;
    mote_status_t result = replace ? mote_replace(m, id, &args[value])
                                   : mote_post(m, id, &args[value]);
    if (replace) {
        while (i && ids[i - 1] != id) {
            --i;
        }
        if (i) {
            T(result == MOTE_OK);
            model[i - 1] = value;
            return;
        }
    }
    if (count == MOTE_QUEUE) {
        T(result == MOTE_FULL);
    } else {
        T(result == MOTE_OK);
        ids[count] = (uint16_t)id;
        model[count++] = value;
    }
}

static void producer_irq(mote_t *m)
{
    produce(m, 0, 299, false);
}

static void trace(uint32_t seed)
{
    unsigned i;
    reset(0);
    count = 0;
    for (i = 0; i < 4000; ++i) {
        seed = seed * 1664525u + 1013904223u;
        if (seed & 0x4000u) {
            if (seed & 0x1000u) {
                mote_host.at = mote_host.unlocks + 1;
                mote_host.pending = producer_irq;
            }
            calls = 0;
            if (!count && !mote_host.pending) {
                T(mote_poll(&a) == MOTE_EMPTY);
            } else {
                OK(mote_poll(&a));
                T(calls == 1 && count && seen[0] == model[0]);
                --count;
                memmove(model, model + 1, count * sizeof *model);
                memmove(ids, ids + 1, count * sizeof *ids);
            }
        } else {
            produce(&a, seed & 1u, (int)((seed >> 8) % 299), (seed & 2u) != 0);
        }
    }
}

int main(void)
{
    unsigned i;
    for (i = 0; i < 300; ++i) {
        args[i] = (int)i;
    }
    for (i = 1; i <= 3; ++i) {
        trace(i);
    }
    if (getenv("MOTE_TEST_SEED")) {
        trace((uint32_t)strtoul(getenv("MOTE_TEST_SEED"), NULL, 10));
    }
    T(mote_init(NULL, NULL, 0, 0) == MOTE_PARAM);
    T(mote_init(&a, NULL, 1, 0) == MOTE_PARAM);
    OK(mote_init(&a, NULL, 0, 0));
    T(mote_post(&a, 0, NULL) == MOTE_PARAM);
    T(mote_now(NULL, NULL) == MOTE_PARAM);
    T(mote_next(&a, NULL) == MOTE_PARAM);
    T(mote_poll(NULL) == MOTE_PARAM);
    T(mote_hook(NULL, NULL, NULL) == MOTE_PARAM);
    T(mote_drops(&a, NULL) == MOTE_PARAM);
    T(mote_loop(NULL) == MOTE_PARAM);
    T(mote_sleep(NULL) == MOTE_PARAM);
    T(mote_stop(&a, MOTE_SLOTS) == MOTE_PARAM);
    deadlines();
    observability();
    fifo();
    schedules();
    interleave();
#if MOTE_MAIL
    mail();
#endif
    puts("MoteOS v2 OK");
    return 0;
}
