/*
 * uart.c —— LM3S6965 UART0 轮询收发
 */
#include "uart.h"

#include "board.h"

void uart_init(uint32_t baud)
{
    /* 关掉 UART 再改分频，避免运行中改配置产生毛刺 */
    UART0_CTL = 0;

    /* 分频 = 时钟 / (16 * 波特率)，整数部分 + 小数部分(1/64) */
    uint32_t clk = BOARD_UART_CLOCK_HZ;
    uint32_t div = (16U * baud);
    uint32_t ibrd = clk / div;
    uint32_t rem  = clk % div;
    uint32_t fbrd = (rem * 64U + div / 2U) / div;
    if (fbrd >= 64U) {
        ibrd += 1U;
        fbrd = 0U;
    }
    UART0_IBRD = ibrd;
    UART0_FBRD = fbrd;

    /* 8N1 + FIFO 使能 */
    UART0_LCRH = UART_LCRH_WLEN8 | UART_LCRH_FEN;

    UART0_CTL = UART_CTL_UARTEN | UART_CTL_TXE | UART_CTL_RXE;
}

bool uart_rx_ready(void)
{
    return (UART0_FR & UART_FR_RXFE) == 0U;
}

uint8_t uart_getc(void)
{
    while (!uart_rx_ready()) {
        /* 空转等待：由调用方的任务节拍保证不会长时间阻塞 */
    }
    return (uint8_t) (UART0_DR & 0xFFU);
}

void uart_putc(uint8_t c)
{
    while ((UART0_FR & UART_FR_TXFF) != 0U) {
        /* 等发送 FIFO 有空位 */
    }
    UART0_DR = c;
}

void uart_write(const uint8_t *data, uint16_t len)
{
    for (uint16_t i = 0; i < len; i++) {
        uart_putc(data[i]);
    }
}

void uart_puts(const char *s)
{
    while (*s != '\0') {
        uart_putc((uint8_t) *s++);
    }
}

void uart_printf_u32(uint32_t v)
{
    char tmp[11];
    uint8_t n = 0;
    if (v == 0U) {
        uart_putc('0');
        return;
    }
    while (v > 0U && n < sizeof(tmp)) {
        tmp[n++] = (char) ('0' + (v % 10U));
        v /= 10U;
    }
    while (n > 0U) {
        uart_putc((uint8_t) tmp[--n]);
    }
}
