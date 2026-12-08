/*
 * FreeRTOSConfig.h —— 本项目固件配置
 *
 * 基于 FreeRTOS 官方 CORTEX_LM3S6965_GCC_QEMU 演示配置裁剪：
 *   - 去掉该演示专用的测试任务栈大小宏与 trace 钩子
 *   - 打开堆栈溢出检测、互斥量、软件定时器、运行时统计
 *   - 保留 QEMU 相关的内核中断优先级设置（QEMU 不建模优先级位宽）
 */
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

/* 时基时钟统一定义在 board.h：QEMU 与真实芯片不同，见那里的说明 */
#include "board.h"

/* ---------- 调度器 ---------- */
#define configUSE_PREEMPTION                    1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configCPU_CLOCK_HZ                      ((unsigned long) BOARD_SYSTICK_CLOCK_HZ)
#define configTICK_RATE_HZ                      ((TickType_t) 1000)
#define configMAX_PRIORITIES                    (6)
#define configMINIMAL_STACK_SIZE                ((unsigned short) 128)
#define configMAX_TASK_NAME_LEN                 (12)
#define configUSE_16_BIT_TICKS                  0
#define configIDLE_SHOULD_YIELD                 1

/* ---------- 内存 ---------- */
/* 只使用动态分配（heap_4），因此不需要额外实现 vApplicationGetIdleTaskMemory 等
 * 静态分配回调；若以后要做静态分配以换取确定性，再打开并补两个回调即可。 */
#define configSUPPORT_STATIC_ALLOCATION         0
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configTOTAL_HEAP_SIZE                   ((size_t) (24 * 1024))
#define configAPPLICATION_ALLOCATED_HEAP        0

/* ---------- 同步/通信原语 ---------- */
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configUSE_QUEUE_SETS                    0
#define configQUEUE_REGISTRY_SIZE               8

/* ---------- 软件定时器 ---------- */
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               3
#define configTIMER_QUEUE_LENGTH                10
#define configTIMER_TASK_STACK_DEPTH            (configMINIMAL_STACK_SIZE)

/* ---------- 调试与健壮性 ---------- */
#define configCHECK_FOR_STACK_OVERFLOW          2
#define configUSE_MALLOC_FAILED_HOOK            1
#define configUSE_TRACE_FACILITY                1
#define configUSE_STATS_FORMATTING_FUNCTIONS    1
#define configGENERATE_RUN_TIME_STATS           0

/* ---------- 中断优先级（Cortex-M3） ---------- */
#define configKERNEL_INTERRUPT_PRIORITY         (255)
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    (0x40)

/* ---------- 可选 API ---------- */
#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_uxTaskGetStackHighWaterMark     1
#define INCLUDE_eTaskGetState                   1
#define INCLUDE_xTimerPendFunctionCall          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1

/* ---------- 断言 ---------- */
void vAssertCalled(const char *file, unsigned long line);
#define configASSERT(x) \
    if ((x) == 0) { vAssertCalled(__FILE__, __LINE__); }

#endif /* FREERTOS_CONFIG_H */
