/* 唯一的应用存储样本，全部外部符号由端口和内核提供。 */
#include "mote_storage.h"
#include "mote_systick.h"
static mote_t instance;

#if MOTE_QUEUE == 16 && MOTE_SLOTS == 8
typedef char ram_budget[sizeof(instance) + sizeof(mote_t *) < 512 ? 1 : -1];
#endif

static void led(mote_t *m, uint16_t id, void *arg, void *ctx)
{
    (void)m;
    (void)id;
    (void)arg;
    (void)ctx;
}

static const mote_entry_t events[] = {MOTE_ENTRY(led, NULL)};

int main(void)
{
    if (mote_init(&instance, events, 1, 0) ||
        mote_every(&instance, 0, 0, NULL, 500, MOTE_DROP) ||
        mote_bind(&instance)) {
        return 1;
    }
    return mote_loop(&instance);
}
