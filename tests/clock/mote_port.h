#include <stdint.h>
#if MOTE_HZ == 48000000u
#define MOTE_MAX_CYCLES 16777216u
#else
#define MOTE_MAX_CYCLES 349999u
#endif
#define MOTE_VECTOR
uint32_t irq_save(void);
void irq_restore(uint32_t key);
void timer_stop(void);
void timer_clear(void);
void timer_start(uint32_t cycles);
bool timer_wrap(void);
uint32_t timer_position(uint32_t span);
void timer_wait(void);
