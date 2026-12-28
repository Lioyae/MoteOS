/* SPDX-License-Identifier: Apache-2.0 */
#include "mote_storage.h"
#include "mote_systick.h"

static void semihost_write0(const char *s)
{
    register const char *p __asm__("r1") = s;
    __asm volatile("movs r0, #0x04\nbkpt 0xAB" : : "r"(p) : "r0");
}

static void semihost_exit(int code)
{
    register int c __asm__("r1") = code;
    __asm volatile("movs r0, #0x18\nbkpt 0xAB" : : "r"(c) : "r0");
}


static mote_t os;
static unsigned blinks;

static void blink(mote_t *m, uint16_t id, void *arg, void *ctx)
{
    (void)m;
    (void)id;
    (void)arg;
    (void)ctx;
    ++blinks;
}

static const mote_entry_t table[] = { MOTE_ENTRY(blink, NULL) };

int main(void)
{
    uint32_t now = 0, drops;
    if (mote_init(&os, table, 1, 0) == MOTE_OK &&
        mote_every(&os, 0, 0, NULL, 1000, MOTE_DROP) == MOTE_OK &&
        mote_bind(&os) == MOTE_OK) {
        while (blinks < 3 && now < 8000) {
            if (mote_poll(&os) == MOTE_EMPTY) {
                mote_sleep(&os);
            }
            mote_now(&os, &now);
        }
        mote_drops(&os, &drops);
        if (blinks == 3 && now >= 3000 && now <= 4000 && !drops) {
            semihost_write0("QEMU_PASS\n");
            semihost_exit(0);
        }
    }
    semihost_write0("QEMU_FAIL\n");
    semihost_exit(1);
    return 1;
}
