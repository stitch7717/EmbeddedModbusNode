/*
 * app_main.c —— 采集节点主程序
 *
 * 三个任务 + 一把互斥量：
 *   rx_task     优先级 4：1ms 轮询 UART，按 t3.5 判帧，解析后立刻回包
 *   sensor_task 优先级 3：每 100ms 刷新量测寄存器（模拟传感器采样）
 *   diag_task   优先级 2：每 5s 打印一行诊断（默认关闭，见 board.h 的 APP_DEBUG_LOG）
 *
 * 为什么用互斥量：rx_task 处理请求时会读写寄存器表，sensor_task 同时在刷新，
 * 不加锁会出现「读到一半被改写」的撕裂值。上位机侧有一条并发读用例专门盯这点。
 *
 * 为什么调试日志默认关闭：UART0 同时是 Modbus 的物理链路，日志会插进帧流，
 * 导致上位机解析到脏数据。调试时用 -DAPP_DEBUG_LOG=1 单独编译一版。
 */
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "board.h"
#include "i2c_temp_sim.h"
#include "modbus_rtu.h"
#include "regs.h"
#include "spi_flash_sim.h"
#include "uart.h"

#if APP_DEBUG_LOG
#define LOG_STR(s) uart_puts(s)
#define LOG_NUM(v) uart_printf_u32((uint32_t) (v))
#else
#define LOG_STR(s) do { } while (0)
#define LOG_NUM(v) do { } while (0)
#endif

static mb_node_t         s_node;
static mb_rx_t           s_rx;
static uint8_t           s_resp[MB_MAX_FRAME];
static SemaphoreHandle_t s_reg_mutex;

/* 总线设备：SPI NOR Flash（标定参数存储）+ I2C 温度传感器 */
static spi_flash_t       s_flash;
static i2c_temp_t        s_temp;

/* ---------- 协议收发 ---------- */

static void handle_frame(void)
{
    uint16_t n = 0;

    /* 拿不到锁就丢这一帧：宁可丢一次请求（上位机会重试），也不阻塞收包链路 */
    if (xSemaphoreTake(s_reg_mutex, pdMS_TO_TICKS(20)) == pdTRUE) {
        n = mb_handle(&s_node, s_rx.buf, s_rx.len, s_resp, sizeof(s_resp));
        xSemaphoreGive(s_reg_mutex);
    }

    if (n > 0U) {
        uart_write(s_resp, n);
    }
}

static void rx_task(void *arg)
{
    (void) arg;
    for (;;) {
        /* 协议层要的是毫秒，不是 tick：必须乘 portTICK_PERIOD_MS 换算，
         * 否则一旦 tick 周期不是 1ms（仿真器时钟与配置不一致时就会这样），
         * t3.5 判帧窗口会被整体放大或缩小。 */
        uint32_t now_ms = (uint32_t) xTaskGetTickCount() * (uint32_t) portTICK_PERIOD_MS;

        while (uart_rx_ready()) {
            mb_rx_feed(&s_rx, uart_getc(), now_ms);
        }
        if (mb_rx_expired(&s_rx, (uint32_t) xTaskGetTickCount() * (uint32_t) portTICK_PERIOD_MS)) {
            handle_frame();
            mb_rx_reset(&s_rx);
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

/* ---------- 传感器采样 ---------- */

static void sensor_task(void *arg)
{
    (void) arg;
    TickType_t last_wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(100));
        if (xSemaphoreTake(s_reg_mutex, pdMS_TO_TICKS(20)) == pdTRUE) {
            regs_tick(&s_node, 100);
            xSemaphoreGive(s_reg_mutex);
        }
    }
}

/* ---------- 诊断输出（仅调试编译） ---------- */

#if APP_DEBUG_LOG
static void diag_task(void *arg)
{
    (void) arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(5000));
        LOG_STR("\r\n[diag] ok=");
        LOG_NUM(s_node.frames_ok);
        LOG_STR(" crc_err=");
        LOG_NUM(s_node.frames_crc_err);
        LOG_STR(" except=");
        LOG_NUM(s_node.frames_exception);
        LOG_STR(" stack_free=");
        LOG_NUM(uxTaskGetStackHighWaterMark(NULL));
        LOG_STR("\r\n");
    }
}
#endif

/* ---------- 总线任务：SPI Flash 往返校验 + I2C 温度采集 ---------- */

/*
 * 采集节点的真实职责之一是「周期性把标定参数写进 SPI Flash，并回读校验」，
 * 现场常见故障就是 Flash 寿命到了写不进去/读出来对不上。
 * 这里每秒做一次写-读-比对，把成功次数和错误次数暴露成 Modbus 寄存器，
 * 上位机侧就能对这两条做阈值告警（测试用例里也断言了它们会随运行增长）。
 */
static void bus_task(void *arg)
{
    (void) arg;
    uint32_t seq = 0;
    uint32_t bus_err = 0;
    uint32_t rw_ok = 0;

    /* 上电先读 JEDEC ID，确认器件在位 */
    uint32_t jedec = spi_flash_read_jedec_id(&s_flash);

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));

        /* --- I2C：把当前模拟温度写进传感器模型，再原路读回 --- */
        float celsius = 0.0f;
        if (xSemaphoreTake(s_reg_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            celsius = (float) ((int16_t) s_node.regs[REG_TEMP_X10]) / 10.0f;
            xSemaphoreGive(s_reg_mutex);
        }
        i2c_temp_set_celsius(&s_temp, celsius);

        uint8_t wbuf[1] = {I2C_TEMP_REG_TEMP};
        uint8_t rbuf[2] = {0};
        if (i2c_temp_write(&s_temp, I2C_TEMP_ADDR_DEFAULT, wbuf, 1) != BUS_OK ||
            i2c_temp_read(&s_temp, I2C_TEMP_ADDR_DEFAULT, rbuf, 2) != BUS_OK) {
            bus_err++;
        }

        /* --- SPI：写一条标定记录（magic + 序号），再读回比对 --- */
        uint8_t page[16] = {0};
        page[0] = 0xA5;
        page[1] = 0x5A;
        page[2] = (uint8_t) (seq >> 24);
        page[3] = (uint8_t) (seq >> 16);
        page[4] = (uint8_t) (seq >> 8);
        page[5] = (uint8_t) seq;
        seq++;

        spi_flash_sector_erase(&s_flash, 0);
        spi_flash_write_enable(&s_flash);
        if (spi_flash_page_program(&s_flash, 0, page, sizeof(page)) != BUS_OK) {
            bus_err++;
        }

        uint8_t verify[16] = {0};
        if (spi_flash_read(&s_flash, 0, verify, sizeof(verify)) != BUS_OK) {
            bus_err++;
        } else if (verify[0] != 0xA5 || verify[1] != 0x5A ||
                   verify[2] != page[2] || verify[5] != page[5]) {
            bus_err++;
        } else {
            rw_ok++;
        }

        /* --- 把总线状态写进寄存器 --- */
        if (xSemaphoreTake(s_reg_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            s_node.regs[REG_FLASH_ID_LOW] = (uint16_t) (jedec & 0xFFFFU);
            s_node.regs[REG_FLASH_ID_HIGH] = (uint16_t) ((jedec >> 16) & 0xFFU);
            s_node.regs[REG_SENSOR_TEMP_X10] = (uint16_t) (int16_t) i2c_temp_get_celsius(&s_temp) * 10;
            s_node.regs[REG_BUS_ERR_COUNT] = (uint16_t) (bus_err & 0xFFFFU);
            s_node.regs[REG_FLASH_RW_COUNT] = (uint16_t) (rw_ok & 0xFFFFU);
            xSemaphoreGive(s_reg_mutex);
        }
    }
}

/* ---------- FreeRTOS 钩子 ---------- */

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void) task;
    (void) name;
    taskDISABLE_INTERRUPTS();
    for (;;) {
    }
}

void vApplicationMallocFailedHook(void)
{
    taskDISABLE_INTERRUPTS();
    for (;;) {
    }
}

void vAssertCalled(const char *file, unsigned long line)
{
    (void) file;
    (void) line;
    taskDISABLE_INTERRUPTS();
    for (;;) {
    }
}

void vApplicationTickHook(void)
{
}

int main(void)
{
    uart_init(BOARD_UART_BAUD);

    regs_init(&s_node);
    mb_rx_init(&s_rx);
    spi_flash_init(&s_flash);
    i2c_temp_init(&s_temp, I2C_TEMP_ADDR_DEFAULT);
    s_reg_mutex = xSemaphoreCreateMutex();
    configASSERT(s_reg_mutex != NULL);

    xTaskCreate(rx_task, "rx", 256, NULL, 4, NULL);
    xTaskCreate(sensor_task, "sensor", 192, NULL, 3, NULL);
    xTaskCreate(bus_task, "bus", 384, NULL, 2, NULL);
#if APP_DEBUG_LOG
    /* 调试任务要拼字符串输出，栈给到 320 字，避免 192 字时踩到栈溢出钩子 */
    xTaskCreate(diag_task, "diag", 320, NULL, 2, NULL);
    LOG_STR("\r\nModbus RTU node (FreeRTOS / QEMU lm3s6965evb)\r\n");
#endif

    vTaskStartScheduler();

    for (;;) {
    }
}
