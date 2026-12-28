/* SPDX-License-Identifier: Apache-2.0 */
#define STM32F030x6
#include "stm32f0xx.h"
#include "mote_storage.h"
#include "mote_systick.h"

static mote_t os;

static void toggle(mote_t *m, uint16_t id, void *arg, void *ctx)
{
    (void)m;
    (void)id;
    (void)arg;
    (void)ctx;
    GPIOA->ODR ^= GPIO_ODR_5;
}

static const mote_entry_t events[] = { MOTE_ENTRY(toggle, NULL) };

int main(void)
{
    /* 复位后使用 8 MHz HSI。外接 LED 串限流电阻到 PA5。 */
    SystemCoreClockUpdate();
    RCC->AHBENR |= RCC_AHBENR_GPIOAEN;
    (void)RCC->AHBENR;
    GPIOA->MODER = (GPIOA->MODER & ~(3u << 10)) | (1u << 10);
    if (SystemCoreClock == MOTE_HZ &&
        mote_init(&os, events, 1, 0) == MOTE_OK &&
        mote_every(&os, 0, 0, NULL, 500, MOTE_DROP) == MOTE_OK &&
        mote_bind(&os) == MOTE_OK) {
        (void)mote_loop(&os);
    }
    for (;;) { }
}
