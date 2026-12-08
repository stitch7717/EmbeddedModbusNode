/*
 * board.h —— LM3S6965（QEMU lm3s6965evb）板级寄存器定义
 *
 * 只定义本项目用到的外设：UART0 + SysTick（SysTick 由 FreeRTOS 端口接管）。
 * 寄存器偏移取自 Stellaris LM3S6965 数据手册 UART 章节。
 */
#ifndef BOARD_H
#define BOARD_H

#include <stdint.h>

#define REG32(addr) (*(volatile uint32_t *) (addr))

/* ---------- UART0 ---------- */
#define UART0_BASE      0x4000C000UL
#define UART0_DR        REG32(UART0_BASE + 0x000)  /* 数据寄存器：读=接收，写=发送 */
#define UART0_FR        REG32(UART0_BASE + 0x018)  /* 状态：bit4 RXFE(空) bit5 TXFF(满) */
#define UART0_IBRD      REG32(UART0_BASE + 0x024)  /* 整数分频 */
#define UART0_FBRD      REG32(UART0_BASE + 0x028)  /* 小数分频 */
#define UART0_LCRH      REG32(UART0_BASE + 0x02C)  /* 线路控制：bit4 FIFO 使能, bit5-6 字长 */
#define UART0_CTL       REG32(UART0_BASE + 0x030)  /* 控制：bit0 UARTEN, bit8 TXE, bit9 RXE */

#define UART_FR_RXFE    (1UL << 4)
#define UART_FR_TXFF    (1UL << 5)
#define UART_LCRH_FEN   (1UL << 4)
#define UART_LCRH_WLEN8 (3UL << 5)
#define UART_CTL_UARTEN (1UL << 0)
#define UART_CTL_TXE    (1UL << 8)
#define UART_CTL_RXE    (1UL << 9)

/* ---------- 板级参数 ---------- */
/*
 * 时钟说明（踩过的坑，面试可以讲的点）：
 *   QEMU 的 lm3s6965evb 机型里 SysTick 的实际频率与真实芯片不一致。按真实芯片的
 *   50MHz 配置 configCPU_CLOCK_HZ 后，实测一个 tick 约 5ms 而不是 1ms
 *   （5 秒墙钟时间只走了 1 秒固件时基），所有延时、超时判定都被放大 5 倍。
 *
 *   由此得到两条工程结论：
 *     1) 协议层的 t3.5 判帧不能把 tick 直接当毫秒用，必须乘 portTICK_PERIOD_MS 换算；
 *     2) 仿真环境的时基必须实测校准，不能假设与真机一致。
 *   上真实开发板时 BOARD_SYSTICK_CLOCK_HZ 保持 50000000 即可。
 */
#define BOARD_SYSTICK_CLOCK_HZ  50000000UL   /* 真实芯片值；QEMU 下实际 tick 会比 1ms 慢，见 README 的时基说明 */
#define BOARD_UART_CLOCK_HZ     50000000UL
#define BOARD_UART_BAUD         115200UL

/* ---------- 设备地址 ---------- */
#define BOARD_MODBUS_ADDR   0x01

/*
 * 调试日志开关。
 * UART0 在 QEMU 里就是 Modbus 的物理链路，任何调试输出都会插进帧流里把报文打乱，
 * 所以默认关闭；本机手动观察时用 -DAPP_DEBUG_LOG=1 重新编译。
 */
#ifndef APP_DEBUG_LOG
#define APP_DEBUG_LOG       0
#endif

#endif /* BOARD_H */
