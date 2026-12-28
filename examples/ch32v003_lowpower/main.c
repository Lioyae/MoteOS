/* SPDX-License-Identifier: Apache-2.0 */
#include "mote_storage.h"
#include "mote_systick.h"
#include "ch32v00x.h"

static mote_t os;
#if !MOTE_TICKLESS
#error "This low-power example requires project-wide MOTE_TICKLESS=1."
#endif

#if MOTE_HZ != 48000000u
#error "This example expects MOTE_HZ=48000000u for CH32V003 at 48MHz."
#endif

#ifndef DEMO_WAKE_PERIOD_MS
#define DEMO_WAKE_PERIOD_MS 2000u
#endif

/* 示波器看 PC1，工作指示灯接 PC0。纯电流测量时两项都设为 0。 */
#ifndef DEMO_MARKER_ENABLE
#define DEMO_MARKER_ENABLE 1
#endif
#ifndef DEMO_LED_DEBUG_ENABLE
#define DEMO_LED_DEBUG_ENABLE 1
#endif

#if (DEMO_MARKER_ENABLE || DEMO_LED_DEBUG_ENABLE) && MOTE_SLOTS < 2
#error "The scope marker uses a second slot"
#endif

enum { EVT_WAKE, EVT_CLEAR };

static volatile uint32_t s_wake_count;

static void uart_putc(char c)
{
    if (c == '\n') {
        uart_putc('\r');
    }
    while ((USART1->STATR & USART_STATR_TXE) == 0u) {
    }
    USART1->DATAR = (uint8_t)c;
}

static void uart_puts(const char *s)
{
    while (*s != '\0') {
        uart_putc(*s++);
    }
}

static void uart_put_u32(uint32_t v)
{
    char buf[10];
    uint8_t n = 0;

    if (v == 0u) {
        uart_putc('0');
        return;
    }
    while (v != 0u && n < sizeof(buf)) {
        buf[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u) {
        uart_putc(buf[--n]);
    }
}

static void gpio_uart_init(void)
{
    RCC->APB2PCENR |= RCC_APB2Periph_GPIOC | RCC_APB2Periph_GPIOD |
                      RCC_APB2Periph_USART1;

    /* PC0 starts as push-pull high so the active-low LED is off during boot.
     * PC1 is an optional wake marker output. */
    GPIOC->CFGLR &= ~(0xFFu << 0);
    GPIOC->CFGLR |= (0x1u << 0) | (0x1u << 4);
    GPIOC->OUTDR |= GPIO_Pin_0;
    GPIOC->OUTDR &= (uint16_t)~GPIO_Pin_1;

    /* PD5 = USART1_TX alternate push-pull, PD6 = floating input. */
    GPIOD->CFGLR &= ~(0xFFu << 20);
    GPIOD->CFGLR |= (0xBu << 20) | (0x4u << 24);

    USART1->BRR = SystemCoreClock / 115200u;
    USART1->CTLR1 = USART_CTLR1_UE | USART_CTLR1_TE;
}

static void quiet_pins_after_boot(void)
{
    while ((USART1->STATR & USART_STATR_TC) == 0u) {
    }
    USART1->CTLR1 = 0;
    RCC->APB2PCENR &= (uint32_t)~RCC_APB2Periph_USART1;

    /* PD5/PD6 analog input: remove UART output/input bias from the measurement. */
    GPIOD->CFGLR &= ~(0xFFu << 20);

    /* PC0 analog input in clean mode; keep it as output-high in diagnostic mode
     * so the wake handler can emit a visible active-low LED pulse. */
#if DEMO_LED_DEBUG_ENABLE
    GPIOC->CFGLR &= ~(0xFu << 0);
    GPIOC->CFGLR |= (0x1u << 0);
    GPIOC->OUTDR |= GPIO_Pin_0;
#else
    GPIOC->CFGLR &= ~(0xFu << 0);
#endif

    /* Keep PC1 as output only when marker is enabled. */
#if DEMO_MARKER_ENABLE
    GPIOC->CFGLR &= ~(0xFu << 4);
    GPIOC->CFGLR |= (0x1u << 4);
#else
    GPIOC->CFGLR &= ~(0xFu << 4);
#if !DEMO_LED_DEBUG_ENABLE
    RCC->APB2PCENR &= (uint32_t)~(RCC_APB2Periph_GPIOC | RCC_APB2Periph_GPIOD);
#endif
#endif
}

static void wake_handler(mote_t *m, uint16_t evt, void *param, void *ctx)
{
    (void)param;
    (void)ctx;
    if (evt == EVT_WAKE) {
        ++s_wake_count;
#if DEMO_MARKER_ENABLE
        GPIOC->OUTDR |= GPIO_Pin_1;
#endif
#if DEMO_LED_DEBUG_ENABLE
        GPIOC->OUTDR &= (uint16_t)~GPIO_Pin_0;
#endif
#if DEMO_MARKER_ENABLE || DEMO_LED_DEBUG_ENABLE
        (void)mote_once(m, 1, EVT_CLEAR, NULL, 10, MOTE_RETRY);
#else
        (void)m;
#endif
    } else {
#if DEMO_LED_DEBUG_ENABLE
        GPIOC->OUTDR |= GPIO_Pin_0;
#endif
#if DEMO_MARKER_ENABLE
        GPIOC->OUTDR &= (uint16_t)~GPIO_Pin_1;
#endif
    }
}

static const mote_entry_t evt_table[] = {
    [EVT_WAKE] = MOTE_ENTRY(wake_handler, NULL),
    [EVT_CLEAR] = MOTE_ENTRY(wake_handler, NULL),
};

int main(void)
{

    SystemInit();
    gpio_uart_init();

    uart_puts("\n==== MoteOS CH32V003 v2 ====\n");
    uart_puts("low-power current measurement, tickless + WCH WFE\n");
    uart_puts("boot print only; USART off after this banner\n");
    uart_puts("wake_ms=");
    uart_put_u32(DEMO_WAKE_PERIOD_MS);
    uart_puts("; marker_pc1=");
    uart_put_u32(DEMO_MARKER_ENABLE);
    uart_puts("; led_debug=");
    uart_put_u32(DEMO_LED_DEBUG_ENABLE);
    uart_puts("\n");

    quiet_pins_after_boot();
    if (SystemCoreClock == MOTE_HZ &&
        mote_init(&os, evt_table, 2, 0) == MOTE_OK &&
        mote_every(&os, 0, EVT_WAKE, NULL, DEMO_WAKE_PERIOD_MS, MOTE_DROP) == MOTE_OK &&
        mote_bind(&os) == MOTE_OK) {
        NVIC_EnableIRQ(SysTick_IRQn);
        (void)mote_loop(&os);
    }
    for (;;) { }
}
