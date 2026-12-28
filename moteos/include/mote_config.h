#ifndef MOTE_CONFIG_H
#define MOTE_CONFIG_H

#ifndef MOTE_QUEUE
#define MOTE_QUEUE 16
#endif
#ifndef MOTE_SLOTS
#define MOTE_SLOTS 8
#endif
#ifndef MOTE_MAIL
#define MOTE_MAIL 1
#endif
#ifndef MOTE_ASSERT
#define MOTE_ASSERT 0
#endif
#ifndef MOTE_TICKLESS
#define MOTE_TICKLESS 0
#endif
#if MOTE_QUEUE < 1 || MOTE_QUEUE > 255 || MOTE_SLOTS < 1 || MOTE_SLOTS > 16
#error "MOTE_QUEUE: 1..255, MOTE_SLOTS: 1..16"
#endif
#if (MOTE_MAIL != 0 && MOTE_MAIL != 1) || (MOTE_ASSERT != 0 && MOTE_ASSERT != 1) || (MOTE_TICKLESS != 0 && MOTE_TICKLESS != 1)
#error "Feature flags must be 0 or 1"
#endif
#endif
