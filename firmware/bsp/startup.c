/*
 * startup.c —— Cortex-M3 启动代码（LM3S6965 / QEMU lm3s6965evb）
 *
 * 自己写而不是沿用厂商驱动库里的 startup.c，原因：
 *   1. 原文件依赖 Luminary 的 hw_*.h 头文件与驱动库，引入后编译链变重；
 *   2. 面试时常被问「中断向量表怎么放、.data 怎么从 Flash 拷到 RAM」，
 *      手写一遍比调库更容易讲清楚。
 *
 * 向量表布局遵循 CMSIS：前 16 项为内核异常，其后为外设中断。
 * SVC/PendSV/SysTick 三项直接指向 FreeRTOS 的移植层实现。
 */
#include <stdint.h>

extern uint32_t _sidata;   /* .data 段在 Flash 中的起始（LMA） */
extern uint32_t _sdata;    /* .data 段在 RAM 中的起始（VMA） */
extern uint32_t _edata;
extern uint32_t _sbss;
extern uint32_t _ebss;
extern uint32_t _estack;

extern int main(void);

void Reset_Handler(void);
void Default_Handler(void);

/* FreeRTOS Cortex-M3 移植层提供的三个异常处理入口 */
extern void vPortSVCHandler(void);
extern void xPortPendSVHandler(void);
extern void xPortSysTickHandler(void);

/* 向量表：64 项（16 内核 + 48 外设），LM3S6965 实际使用前 43 个外设中断 */
__attribute__((section(".isr_vector"), used))
void (*const g_pfnVectors[64])(void) = {
    (void (*)(void)) &_estack,   /* 初始栈顶 */
    Reset_Handler,
    Default_Handler,             /* NMI */
    Default_Handler,             /* HardFault */
    Default_Handler,             /* MemManage */
    Default_Handler,             /* BusFault */
    Default_Handler,             /* UsageFault */
    0, 0, 0, 0,                  /* 保留 */
    vPortSVCHandler,             /* SVCall */
    Default_Handler,             /* DebugMon */
    0,
    xPortPendSVHandler,          /* PendSV */
    xPortSysTickHandler,         /* SysTick */
    /* ---- 外设中断（GPIO/UART/定时器等）统一进默认处理，本项目未用中断 ---- */
    Default_Handler, Default_Handler, Default_Handler, Default_Handler,
    Default_Handler, Default_Handler, Default_Handler, Default_Handler,
    Default_Handler, Default_Handler, Default_Handler, Default_Handler,
    Default_Handler, Default_Handler, Default_Handler, Default_Handler,
    Default_Handler, Default_Handler, Default_Handler, Default_Handler,
    Default_Handler, Default_Handler, Default_Handler, Default_Handler,
    Default_Handler, Default_Handler, Default_Handler, Default_Handler,
    Default_Handler, Default_Handler, Default_Handler, Default_Handler,
    Default_Handler, Default_Handler, Default_Handler, Default_Handler,
    Default_Handler, Default_Handler, Default_Handler, Default_Handler,
    Default_Handler, Default_Handler, Default_Handler,
};

void Reset_Handler(void)
{
    /* 1. 把 .data 初值从 Flash 搬到 RAM */
    uint32_t *src = &_sidata;
    uint32_t *dst = &_sdata;
    while (dst < &_edata) {
        *dst++ = *src++;
    }

    /* 2. .bss 清零 */
    dst = &_sbss;
    while (dst < &_ebss) {
        *dst++ = 0U;
    }

    /* 3. 进 main（main 里再启动调度器） */
    (void) main();

    for (;;) {
    }
}

void Default_Handler(void)
{
    for (;;) {
    }
}
