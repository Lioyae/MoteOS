/* SPDX-License-Identifier: Apache-2.0 */
#include "mote_storage.h"
#include "mote_systick.h"
#include "ciu32f003_std.h"

static mote_t os;

enum { EVT_LED, EVT_UART, EVT_HEART };
static uint8_t bytes[32], lengths[32];
static mote_box_t uart_mb = {bytes, lengths, sizeof bytes, sizeof lengths, 32, 1, 0, 0};

static void led_handler(mote_t *m, uint16_t evt, void *param, void *ctx)
{
    (void)m; (void)evt; (void)param; (void)ctx;
    std_gpio_toggle_pin(GPIOB, GPIO_PIN_1);  /* PB1：野火核心板 LED */
}

static void uart_handler(mote_t *m, uint16_t id, void *arg, void *ctx)
{
    uint8_t c, len;
    (void)arg;
    (void)ctx;
    if (mote_receive(m, id, &c, sizeof c, &len) == MOTE_OK) {
        while (!(UART1->ISR & UART_FLAG_TXE)) { }
        std_uart_tx_write_data(UART1, c);
    }
}

static void heartbeat(mote_t *m, uint16_t evt, void *param, void *ctx)
{
    (void)m; (void)evt; (void)param; (void)ctx;
    std_gpio_toggle_pin(GPIOB, GPIO_PIN_0);  /* PB0：第二颗 LED */
}

static const mote_entry_t events[] = {
    MOTE_ENTRY(led_handler, NULL),
    {uart_handler, NULL, &uart_mb},
    MOTE_ENTRY(heartbeat, NULL)
};

static void clock_init(void)
{
    std_flash_set_latency(FLASH_LATENCY_1CLK);

    std_rcc_rch_enable();
    while (std_rcc_get_rch_ready() != RCC_CSR1_RCHRDY) { }

    std_rcc_set_sysclk_source(RCC_SYSCLK_SRC_RCH);
    while (std_rcc_get_sysclk_source() != RCC_SYSCLK_SRC_STATUS_RCH) { }

    std_rcc_set_ahbdiv(RCC_HCLK_DIV1);
    std_rcc_set_apbdiv(RCC_PCLK_DIV1);
    SystemCoreClock = RCH_VALUE;
}

/* ---- 外设初始化 ---- */
static void gpio_init(void)
{
    std_gpio_init_t cfg = { 0 };

    /* 时钟：GPIOA（UART1 引脚）、GPIOB（LED）、UART1 */
    std_rcc_gpio_clk_enable(RCC_PERIPH_CLK_GPIOA);
    std_rcc_gpio_clk_enable(RCC_PERIPH_CLK_GPIOB);
    std_rcc_apb2_clk_enable(RCC_PERIPH_CLK_UART1);

    /* LED：PB0/PB1 推挽输出，上拉 */
    cfg.pin = GPIO_PIN_0;
    cfg.mode = GPIO_MODE_OUTPUT;
    cfg.pull = GPIO_PULLUP;
    cfg.output_type = GPIO_OUTPUT_PUSHPULL;
    std_gpio_init(GPIOB, &cfg);

    cfg.pin = GPIO_PIN_1;
    std_gpio_init(GPIOB, &cfg);

    /* ⚠ UART1 引脚：查你的板子原理图/数据手册填写！
     * AF1 与 AF5 是两套可选映射（可用 std_uart_pin_swap_enable 切换），
     * 下面以 PA2/PA3 + AF1 为例，按实际接线改 port/pin/alternate。 */
    cfg.pin = GPIO_PIN_2 | GPIO_PIN_3;
    cfg.mode = GPIO_MODE_ALTERNATE;
    cfg.pull = GPIO_PULLUP;
    cfg.alternate = GPIO_AF1_UART1;
    std_gpio_init(GPIOA, &cfg);
}

static void uart_init(void)
{
    std_uart_init_t ucfg;

    std_uart_struct_init(&ucfg);
    ucfg.direction = UART_DIRECTION_SEND_RECEIVE;
    ucfg.baudrate = 115200;
    ucfg.wordlength = UART_WORDLENGTH_8BITS;
    ucfg.stopbits = UART_STOPBITS_1;
    ucfg.parity = UART_PARITY_NONE;
    std_uart_init(UART1, &ucfg);

    std_uart_cr1_interrupt_enable(UART1, UART_CR1_INTERRUPT_RXNE);
    NVIC_EnableIRQ(UART1_IRQn);
}

int main(void)
{
    clock_init();
    if (SystemCoreClock != MOTE_HZ ||
        mote_init(&os, events, 3, 0) != MOTE_OK ||
        mote_every(&os, 0, EVT_LED, NULL, 500, MOTE_DROP) != MOTE_OK ||
        mote_every(&os, 1, EVT_HEART, NULL, 1000, MOTE_DROP) != MOTE_OK ||
        mote_bind(&os) != MOTE_OK) {
        for (;;) { }
    }
    gpio_init();
    uart_init();
    (void)mote_loop(&os);
    for (;;) { }
}

void UART1_IRQHandler(void)
{
    if (UART1->ISR & UART_FLAG_RXNE) {
        uint8_t c = (uint8_t)std_uart_rx_read_data(UART1);
        (void)mote_send(&os, EVT_UART, &c, 1);
    }
}
