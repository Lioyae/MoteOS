/* SPDX-License-Identifier: Apache-2.0 */
#include "mote_storage.h"
#include "mote_systick.h"
#include "ch32v00x.h"

static mote_t os;

enum { EVT_LED, EVT_UART, EVT_HEART };
static uint8_t bytes[MOTE_QUEUE], lengths[MOTE_QUEUE];
static mote_box_t uart_mb = {bytes, lengths, sizeof bytes, sizeof lengths, MOTE_QUEUE, 1, 0, 0};

static void led_handler(mote_t *m, uint16_t evt, void *param, void *ctx)
{
    (void)m; (void)evt; (void)param; (void)ctx;
    GPIOC->OUTDR ^= GPIO_Pin_0;  /* 翻转 PC0 */
}

static void uart_handler(mote_t *m, uint16_t id, void *arg, void *ctx)
{
    uint8_t c, len;
    (void)arg;
    (void)ctx;
    if (mote_receive(m, id, &c, sizeof c, &len) == MOTE_OK) {
        while (!(USART1->STATR & USART_STATR_TXE)) { }
        USART1->DATAR = c;
    }
}

static void heartbeat(mote_t *m, uint16_t evt, void *param, void *ctx)
{
    (void)m; (void)evt; (void)param; (void)ctx;
    GPIOC->OUTDR ^= GPIO_Pin_1;  /* 翻转 PC1 */
}

static const mote_entry_t events[] = {
    MOTE_ENTRY(led_handler, NULL),
    {uart_handler, NULL, &uart_mb},
    MOTE_ENTRY(heartbeat, NULL)
};

static void gpio_init(void)
{
    RCC->APB2PCENR |= RCC_APB2Periph_GPIOC | RCC_APB2Periph_GPIOD
                      | RCC_APB2Periph_USART1;

    /* PC0/PC1：10MHz 推挽输出 */
    GPIOC->CFGLR &= ~(0xFF << 0);
    GPIOC->CFGLR |= (0x1 << 0) | (0x1 << 4);

    /* PD5 = USART1_TX：50MHz 复用推挽；PD6 = USART1_RX：浮空输入 */
    GPIOD->CFGLR &= ~(0xFF << 20);
    GPIOD->CFGLR |= (0xB << 20) | (0x4 << 24);

    USART1->BRR = SystemCoreClock / 115200;
    USART1->CTLR1 = USART_CTLR1_UE | USART_CTLR1_TE | USART_CTLR1_RE
                    | USART_CTLR1_RXNEIE;
    NVIC_EnableIRQ(USART1_IRQn);
}

int main(void)
{
    SystemInit();
    if (SystemCoreClock != MOTE_HZ ||
        mote_init(&os, events, 3, 0) != MOTE_OK ||
        mote_every(&os, 0, EVT_LED, NULL, 500, MOTE_DROP) != MOTE_OK ||
        mote_every(&os, 1, EVT_HEART, NULL, 1000, MOTE_DROP) != MOTE_OK ||
        mote_bind(&os) != MOTE_OK) {
        for (;;) { }
    }
    NVIC_EnableIRQ(SysTick_IRQn);
    gpio_init();
    (void)mote_loop(&os);
    for (;;) { }
}

void __attribute__((interrupt("machine"))) USART1_IRQHandler(void)
{
    if (USART1->STATR & USART_STATR_RXNE) {
        uint8_t c = (uint8_t)(USART1->DATAR & 0xFF);
        (void)mote_send(&os, EVT_UART, &c, 1);
    }
}
