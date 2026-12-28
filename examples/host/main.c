/* SPDX-License-Identifier: Apache-2.0 */
#include <stdio.h>
#include "mote_storage.h"
#include "mote_port.h"

static mote_t os;
static unsigned blinks;

static void toggle(mote_t *m, uint16_t id, void *arg, void *ctx)
{
    uint32_t now;
    (void)id;
    (void)arg;
    (void)ctx;
    if (mote_now(m, &now) == MOTE_OK) {
        ++blinks;
        printf("%lu ms  LED %s\n", (unsigned long)now, blinks & 1u ? "ON" : "OFF");
    }
}

static const mote_entry_t events[] = { MOTE_ENTRY(toggle, NULL) };

int main(void)
{
    unsigned i;
    if (mote_init(&os, events, 1, 0) != MOTE_OK ||
        mote_every(&os, 0, 0, NULL, 500, MOTE_DROP) != MOTE_OK) {
        return 1;
    }
    for (i = 0; i < 4; ++i) {
        mote_advance(&os, 500);
        if (mote_poll(&os) != MOTE_OK) {
            return 1;
        }
    }
    return blinks == 4 ? 0 : 1;
}
