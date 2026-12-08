/*
 * uart.h —— LM3S6965 UART0 轮询驱动
 *
 * 为什么用轮询而不是中断：
 *   本项目 UART 只承载 Modbus RTU 与调试日志两件事，115200 波特率下字节间隔约
 *   87us，用 1ms 周期的收包任务轮询 + FIFO 足够；相比之下中断方式需要处理
 *   FIFO 门限与中断优先级，反而增加排查成本。这个取舍在 README 里写明了，
 *   如果要接真实设备、换成 9600 长帧场景，应当切到中断 + 定时器测 t3.5。
 */
#ifndef UART_H
#define UART_H

#include <stdbool.h>
#include <stdint.h>

void uart_init(uint32_t baud);
bool uart_rx_ready(void);
uint8_t uart_getc(void);
void uart_putc(uint8_t c);
void uart_write(const uint8_t *data, uint16_t len);
void uart_puts(const char *s);
void uart_printf_u32(uint32_t v);

#endif /* UART_H */
