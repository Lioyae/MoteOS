/* SPDX-License-Identifier: Apache-2.0 */
#include "mote_storage.h"
#include "mote_systick.h"
#define STM32F103xB
#include "stm32f1xx.h"

static mote_t os;

enum { EVT_LED, EVT_UART, EVT_HEART };
static uint8_t bytes[MOTE_QUEUE], lengths[MOTE_QUEUE];
static mote_box_t uart_mb = {bytes, lengths, sizeof bytes, sizeof lengths, MOTE_QUEUE, 1, 0, 0};

static void led_handler(mote_t *m, uint16_t evt, void *param, void *ctx)
{
    (void)m; (void)evt; (void)param; (void)ctx;
    GPIOC->ODR ^= (1u << 13);  /* 翻转 PC13 */
}

static void uart_handler(mote_t *m, uint16_t id, void *arg, void *ctx)
{
    uint8_t c, len;
    (void)arg;
    (void)ctx;
    if (mote_receive(m, id, &c, sizeof c, &len) == MOTE_OK) {
        while (!(USART1->SR & USART_SR_TXE)) { }
        USART1->DR = c;
    }
}

static void heartbeat(mote_t *m, uint16_t evt, void *param, void *ctx)
{
    (void)m; (void)evt; (void)param; (void)ctx;
    GPIOC->ODR ^= (1u << 14);  /* 翻转 PC14 */
}

static const mote_entry_t events[] = {
    MOTE_ENTRY(led_handler, NULL),
    {uart_handler, NULL, &uart_mb},
    MOTE_ENTRY(heartbeat, NULL)
};

static void gpio_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPCEN | RCC_APB2ENR_USART1EN
                    | RCC_APB2ENR_IOPAEN;

    /* PC13/PC14：2MHz 推挽输出 */
    GPIOC->CRH &= ~(0xFF << 20);
    GPIOC->CRH |= (0x2 << 20) | (0x2 << 24);

    /* PA9 = USART1_TX：复用推挽；PA10 = USART1_RX：浮空输入 */
    GPIOA->CRH &= ~(0xFF << 4);
    GPIOA->CRH |= (0xB << 4) | (0x4 << 8);

    USART1->BRR = SystemCoreClock / 115200;
    USART1->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE
                  | USART_CR1_RXNEIE;
    NVIC_EnableIRQ(USART1_IRQn);
}

int main(void)
{
    SystemInit();
    SystemCoreClockUpdate();
    if (SystemCoreClock != MOTE_HZ ||
        mote_init(&os, events, 3, 0) != MOTE_OK ||
        mote_every(&os, 0, EVT_LED, NULL, 500, MOTE_DROP) != MOTE_OK ||
        mote_every(&os, 1, EVT_HEART, NULL, 1000, MOTE_DROP) != MOTE_OK ||
        mote_bind(&os) != MOTE_OK) {
        for (;;) { }
    }
    gpio_init();
    (void)mote_loop(&os);
    for (;;) { }
}

void USART1_IRQHandler(void)
{
    if (USART1->SR & USART_SR_RXNE) {
        uint8_t c = (uint8_t)(USART1->DR & 0xFF);
        (void)mote_send(&os, EVT_UART, &c, 1);
    }
}
