/* SPDX-License-Identifier: Apache-2.0 */
#include "mote_hal.h"

static const mote_entry_t *lookup(const mote_t *m, uint16_t id)
{
    return m && id < m->size && m->table[id].handler ? &m->table[id] : NULL;
}

static bool ordinary(const mote_t *m, uint16_t id)
{
    const mote_entry_t *e = lookup(m, id);
#if MOTE_MAIL
    return e && !e->box;
#else
    return e != NULL;
#endif
}

static bool failed(const mote_t *m)
{
#if MOTE_MAIL
    return m->fault;
#else
    (void)m;
    return false;
#endif
}

mote_status_t mote_init(mote_t *m, const mote_entry_t *table, uint16_t n, uint32_t start)
{
    size_t i;
    if (!m || (n && !table)) {
        return MOTE_PARAM;
    }
#if MOTE_MAIL
    for (i = 0; i < n; ++i) {
        mote_box_t *b = table[i].box;
        size_t j;
        if (!b) {
            continue;
        }
        if (!table[i].handler || !b->data || !b->lengths ||
            b->depth - 1u >= 255 || b->width - 1u >= 255 ||
            b->entries < b->depth || b->bytes < (uint32_t)b->depth * b->width) {
            return MOTE_PARAM;
        }
        for (j = 0; j < i; ++j) {
            if (table[j].box == b) {
                return MOTE_PARAM;
            }
        }
    }
    for (i = 0; i < n; ++i) {
        if (table[i].box) {
            table[i].box->head = table[i].box->count = 0;
        }
    }
#endif
    for (i = 0; i < sizeof *m; ++i) {
        ((unsigned char *)m)[i] = 0;
    }
    m->table = table;
    m->size = n;
    m->now = start;
    m->hook = NULL;
#if MOTE_MAIL
    m->receiving = NULL;
#endif
    return MOTE_OK;
}

/* head + offset 至多跨一圈，窄化放在回绕之后。 */
#if MOTE_MAIL || (MOTE_QUEUE & (MOTE_QUEUE - 1))
static unsigned index_at(unsigned pos, unsigned limit)
{
    return pos >= limit ? pos - limit : pos;
}

#endif

static uint8_t queue_index(unsigned pos)
{
#if (MOTE_QUEUE & (MOTE_QUEUE - 1)) == 0
    return pos & (MOTE_QUEUE - 1);
#else
    return index_at(pos, MOTE_QUEUE);
#endif
}

static void append(mote_t *m, uint16_t id, void *arg)
{
    mote_event_t *e = &m->queue[queue_index(m->head + m->count)];
    CHECK(m->count < MOTE_QUEUE);
    e->arg = arg;
    e->id = id;
    ++m->count;
}

static mote_status_t drop(mote_t *m, uint16_t id)
{
    ++m->total;
    if (m->hook) {
        ++m->batch;
        m->last = id;
        m->pending = 1;
    }
    return MOTE_FULL;
}

static mote_status_t enqueue(mote_t *m, uint16_t id, void *arg, unsigned policy)
{
    unsigned left;
    if (policy == MOTE_LATEST) {
        for (left = m->count; left; --left) {
            mote_event_t *e = &m->queue[queue_index(m->head + left - 1)];
            if (e->id == id) {
                e->arg = arg;
                return MOTE_OK;
            }
        }
    }
    if (m->count == MOTE_QUEUE) {
        return policy == MOTE_RETRY ? MOTE_FULL : drop(m, id);
    }
    append(m, id, arg);
    return MOTE_OK;
}

static mote_status_t post(mote_t *m, uint16_t id, void *arg, unsigned policy)
{
    uint32_t key;
    mote_status_t result;
    if (!ordinary(m, id)) {
        return MOTE_PARAM;
    }
    key = mote_lock(m);
    result = failed(m) ? MOTE_CORRUPT : enqueue(m, id, arg, policy);
    mote_unlock(m, key);
    return result;
}

mote_status_t mote_post(mote_t *m, uint16_t id, void *arg)
{
    return post(m, id, arg, MOTE_DROP);
}

mote_status_t mote_replace(mote_t *m, uint16_t id, void *arg)
{
    return post(m, id, arg, MOTE_LATEST);
}

mote_status_t mote_hook(mote_t *m, mote_hook_t hook, void *ctx)
{
    uint32_t key;
    if (!m) {
        return MOTE_PARAM;
    }
    key = mote_lock(m);
    if (m->driving) {
        mote_unlock(m, key);
        return MOTE_BUSY;
    }
    m->hook = hook;
    m->hook_ctx = ctx;
    m->pending = 0;
    m->batch = 0;
    mote_unlock(m, key);
    return MOTE_OK;
}

mote_status_t mote_drops(mote_t *m, uint32_t *out)
{
    uint32_t key;
    if (!m || !out) {
        return MOTE_PARAM;
    }
    key = mote_lock(m);
    *out = m->total;
    mote_unlock(m, key);
    return MOTE_OK;
}

#if MOTE_MAIL
static bool damaged(const mote_box_t *b)
{
    return b->head >= b->depth || b->count > b->depth;
}

static void copy_bytes(uint8_t *dst, const uint8_t *src, unsigned len)
{
    while (len--) {
        *dst++ = *src++;
    }
}

mote_status_t mote_send(mote_t *m, uint16_t id, const void *src, size_t len)
{
    const mote_entry_t *entry = lookup(m, id);
    mote_box_t *b;
    uint32_t key;
    mote_status_t result = MOTE_OK;
    if (!entry || !(b = entry->box) || !src || !len || len > b->width) {
        return MOTE_PARAM;
    }
    key = mote_lock(m);
    if (failed(m) || damaged(b)) {
        result = MOTE_CORRUPT;
    } else if (m->count == MOTE_QUEUE || b->count == b->depth) {
        result = drop(m, id);
    } else {
        unsigned tail = index_at(b->head + b->count, b->depth);
        copy_bytes(b->data + tail * b->width, src, len);
        b->lengths[tail] = (uint8_t)len;
        ++b->count;
        append(m, id, b);
    }
    mote_unlock(m, key);
    return result;
}

mote_status_t mote_receive(mote_t *m, uint16_t id, void *dst, size_t cap, uint8_t *len)
{
    const mote_entry_t *entry = lookup(m, id);
    mote_box_t *b;
    uint32_t key;
    mote_status_t result = MOTE_OK;
    if (!entry || !(b = entry->box) || !dst || !len) {
        return MOTE_PARAM;
    }
    key = mote_lock(m);
    if (m->receiving != b) {
        result = MOTE_EMPTY;
    } else if (damaged(b) || !b->count || !b->lengths[b->head] ||
               b->lengths[b->head] > b->width) {
        result = MOTE_CORRUPT;
    } else {
        *len = b->lengths[b->head];
        if (*len > cap) {
            result = MOTE_TOO_SMALL;
        } else {
            copy_bytes(dst, b->data + b->head * b->width, *len);
            b->head = index_at(b->head + 1, b->depth);
            --b->count;
            m->receiving = NULL;
        }
    }
    mote_unlock(m, key);
    return result;
}
#endif

static uint32_t time_locked(mote_t *m)
{
    mote_sync(m);
    return m->now;
}

mote_status_t mote_now(mote_t *m, uint32_t *out)
{
    uint32_t key;
    if (!m || !out) {
        return MOTE_PARAM;
    }
    key = mote_lock(m);
    *out = time_locked(m);
    mote_unlock(m, key);
    return MOTE_OK;
}

static mote_status_t schedule(mote_t *m, uint16_t slot, uint16_t id, void *arg,
                              uint32_t ms, mote_policy_t policy, bool repeat)
{
    mote_slot_t *s;
    uint32_t key;
    mote_status_t result = MOTE_OK;
    if (!ordinary(m, id) || slot >= MOTE_SLOTS || ms - 1u >= INT32_MAX ||
        (unsigned)policy > MOTE_LATEST || (repeat && policy == MOTE_RETRY)) {
        return MOTE_PARAM;
    }
    s = &m->slots[slot];
    key = mote_lock(m);
    if (failed(m)) {
        result = MOTE_CORRUPT;
    } else if (!repeat && s->active && s->period) {
        result = MOTE_BUSY;
    } else {
        s->due = time_locked(m) + ms;
        s->period = repeat ? ms : 0;
        s->arg = arg;
        s->id = id;
        s->policy = (uint8_t)policy;
        s->active = 1;
    }
    mote_unlock(m, key);
    return result;
}

mote_status_t mote_once(mote_t *m, uint16_t slot, uint16_t id, void *arg,
                        uint32_t ms, mote_policy_t policy)
{
    return schedule(m, slot, id, arg, ms, policy, false);
}

mote_status_t mote_every(mote_t *m, uint16_t slot, uint16_t id, void *arg,
                         uint32_t ms, mote_policy_t policy)
{
    return schedule(m, slot, id, arg, ms, policy, true);
}

static mote_status_t change(mote_t *m, uint16_t slot, uint32_t ms, bool once)
{
    mote_slot_t *s;
    uint32_t key;
    mote_status_t result = MOTE_OK;
    if (!m || slot >= MOTE_SLOTS || ms > INT32_MAX) {
        return MOTE_PARAM;
    }
    s = &m->slots[slot];
    key = mote_lock(m);
    if (failed(m)) {
        result = MOTE_CORRUPT;
    } else if (!s->active) {
        result = MOTE_NOT_FOUND;
    } else if (once && s->period) {
        result = MOTE_BUSY;
    } else if (!ms) {
        s->active = 0;
    } else {
        s->due = time_locked(m) + ms;
        if (s->period) {
            s->period = ms;
        }
    }
    mote_unlock(m, key);
    return result;
}

mote_status_t mote_restart(mote_t *m, uint16_t slot, uint32_t ms)
{
    return ms ? change(m, slot, ms, false) : MOTE_PARAM;
}

mote_status_t mote_cancel(mote_t *m, uint16_t slot)
{
    return change(m, slot, 0, true);
}

mote_status_t mote_stop(mote_t *m, uint16_t slot)
{
    return change(m, slot, 0, false);
}

/* 以 now 为基准。INT32_MAX + 1 是内部距离上界，绝对截止可取任意值。 */
static uint32_t next_locked(mote_t *m)
{
    uint32_t now = time_locked(m);
    uint32_t best = UINT32_C(0x80000000);
    unsigned i;
    for (i = 0; i < MOTE_SLOTS; ++i) {
        if (m->slots[i].active) {
            uint32_t delta = m->slots[i].due - now;
            if (delta > INT32_MAX) {
                return 0;
            }
            if (delta < best) {
                best = delta;
            }
        }
    }
    return best;
}

mote_status_t mote_next(mote_t *m, mote_due_t *out)
{
    uint32_t key, due;
    if (!m || !out) {
        return MOTE_PARAM;
    }
    key = mote_lock(m);
    due = next_locked(m);
    out->valid = due <= INT32_MAX;
    out->ms = out->valid ? due : 0;
    mote_unlock(m, key);
    return MOTE_OK;
}

static bool timers(mote_t *m)
{
    unsigned visited = 0;
    for (;;) {
        uint32_t key = mote_lock(m);
        uint32_t now = time_locked(m);
        uint32_t late = 0;
        unsigned i, best = MOTE_SLOTS;
        mote_slot_t *s;
        mote_status_t result;
        for (i = 0; i < MOTE_SLOTS; ++i) {
            s = &m->slots[i];
            if (s->active && !(visited & (1u << i))) {
                uint32_t age = now - s->due;
                if (age <= INT32_MAX && (best == MOTE_SLOTS || age > late)) {
                    late = age;
                    best = i;
                }
            }
        }
        if (best == MOTE_SLOTS) {
            mote_unlock(m, key);
            return visited != 0;
        }
        visited |= 1u << best;
        s = &m->slots[best];
        result = enqueue(m, s->id, s->arg, s->policy);
        if (s->period) {
            s->due = now + (s->period - late % s->period);
        } else if (result == MOTE_FULL && s->policy == MOTE_RETRY) {
            s->due = now + 1;
        } else {
            s->active = 0;
        }
        mote_unlock(m, key);
    }
}

static mote_status_t claim(mote_t *m)
{
    if (failed(m)) {
        return MOTE_CORRUPT;
    }
    if (m->driving) {
        return MOTE_BUSY;
    }
    m->driving = 1;
    return MOTE_OK;
}

mote_status_t mote_poll(mote_t *m)
{
    uint32_t key;
    mote_status_t result;
    if (!m) {
        return MOTE_PARAM;
    }
    key = mote_lock(m);
    result = key ? MOTE_BUSY : claim(m);
    mote_unlock(m, key);
    if (result != MOTE_OK) {
        return result;
    }
    result = timers(m) ? MOTE_OK : MOTE_EMPTY;
    key = mote_lock(m);
    if (m->pending) {
        uint32_t total = m->total, batch = m->batch;
        uint16_t last = m->last;
        m->pending = 0;
        m->batch = 0;
        mote_unlock(m, key);
        m->hook(m, total, batch, last, m->hook_ctx);
        result = MOTE_OK;
        key = mote_lock(m);
    }
    if (m->count) {
        mote_event_t e = m->queue[m->head];
        const mote_entry_t *entry = &m->table[e.id];
        --m->count;
        m->head = queue_index(m->head + 1);
#if MOTE_MAIL
        m->receiving = entry->box;
#endif
        mote_unlock(m, key);
        entry->handler(m, e.id, e.arg, entry->ctx);
        result = MOTE_OK;
        key = mote_lock(m);
#if MOTE_MAIL
        if (m->receiving) {
            m->fault = true;
            result = MOTE_CORRUPT;
            CHECK(!m->receiving);
        }
#endif
    }
    m->driving = 0;
    mote_unlock(m, key);
    return result;
}

mote_status_t mote_sleep(mote_t *m)
{
    uint32_t key;
    mote_status_t result;
    if (!m) {
        return MOTE_PARAM;
    }
    key = mote_lock(m);
    result = key ? MOTE_BUSY : claim(m);
    if (result == MOTE_OK) {
        uint32_t remaining = next_locked(m);
        if (!m->count && !m->pending && remaining) {
            mote_wait(m, remaining);
        } else {
            result = MOTE_BUSY;
        }
        m->driving = 0;
    }
    mote_unlock(m, key);
    return result;
}

mote_status_t mote_loop(mote_t *m)
{
    for (;;) {
        mote_status_t result = mote_poll(m);
        if (result == MOTE_EMPTY) {
            mote_sleep(m);
        } else if (result != MOTE_OK) {
            return result;
        }
    }
}
