/* 仅供交叉编译，无外设行为。 */
#include <stdint.h>
typedef struct {
    volatile uint32_t CTLR, SR, CNT, reserved, CMP;
} SysTick_Type;
#define SysTick ((SysTick_Type *)0xe000f000u)
#define SysTick_IRQn 12
static inline void NVIC_ClearPendingIRQ(unsigned n) { (void)n; }
static inline void __WFI(void) { __asm__ volatile("wfi" ::: "memory"); }
