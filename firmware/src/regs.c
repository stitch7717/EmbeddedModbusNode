/*
 * regs.c —— 量测数据模拟与诊断量同步
 *
 * 没有真实传感器时用确定性的三角波 + 相位偏移模拟温度/湿度/电压/电流，
 * 好处是测试脚本可以按公式预测取值范围，做上下界断言而不会因随机数抖动。
 */
#include "regs.h"

#include <string.h>

static uint32_t s_uptime_ms;
static uint32_t s_uptime_s;

void regs_init(mb_node_t *node)
{
    mb_node_init(node, 0x01);
    s_uptime_ms = 0;
    s_uptime_s = 0;

    node->regs[REG_TEMP_X10]       = 235;   /* 23.5 ℃ */
    node->regs[REG_HUMI_X10]       = 552;   /* 55.2 %RH */
    node->regs[REG_VOLT_X100]      = 22000; /* 220.00 V */
    node->regs[REG_CURR_X100]      = 1520;  /* 15.20 A */
    node->regs[REG_RUN_STATUS]     = 1;
    node->regs[REG_ALARM_BITS]     = 0;
    node->regs[REG_FRAME_COUNTER]  = 0;
    node->regs[REG_UPTIME_S]       = 0;

    node->regs[REG_SETPOINT_TEMP]  = 240;
    node->regs[REG_SETPOINT_HUMI]  = 550;
    node->regs[REG_ALARM_THRESH]   = 600;
    node->regs[REG_DEVICE_ADDR]    = 0x01;

    node->regs[REG_CRC_ERR_COUNT]  = 0;
    node->regs[REG_EXCEPTION_COUNT]= 0;
    node->regs[REG_FW_VERSION]     = FW_VERSION_VALUE;
}

/* 三角波：周期 period_ms，峰值 amp，返回 -amp..+amp */
static int32_t triangle(uint32_t t_ms, uint32_t period_ms, int32_t amp)
{
    if (period_ms == 0U) {
        return 0;
    }
    uint32_t phase = t_ms % period_ms;
    uint32_t half = period_ms / 2U;
    if (phase < half) {
        return (int32_t) ((int64_t) amp * phase / (int32_t) half);
    }
    return (int32_t) (amp - (int64_t) amp * (phase - half) / (int32_t) half * 2);
}

void regs_tick(mb_node_t *node, uint32_t elapsed_ms)
{
    s_uptime_ms += elapsed_ms;
    s_uptime_s = s_uptime_ms / 1000U;

    /* 温度 23.5℃ ± 1.5℃，周期 60s */
    int32_t temp = 235 + triangle(s_uptime_ms, 60000U, 15) / 10;
    node->regs[REG_TEMP_X10] = (uint16_t) temp;

    /* 湿度 55.2% ± 3%，周期 90s，相位错开 */
    int32_t humi = 552 + triangle(s_uptime_ms + 20000U, 90000U, 30) / 10;
    node->regs[REG_HUMI_X10] = (uint16_t) humi;

    /* 电压 220V ± 2V，周期 30s */
    node->regs[REG_VOLT_X100] = (uint16_t) (22000 + triangle(s_uptime_ms + 5000U, 30000U, 200));

    /* 电流随设定温度线性变化：设定越低，负载越大 */
    uint16_t sp = node->regs[REG_SETPOINT_TEMP];
    int32_t curr = 1000 + (int32_t) (260U - (sp > 300U ? 300U : sp)) * 12;
    node->regs[REG_CURR_X100] = (uint16_t) (curr < 0 ? 0 : curr);

    /* 告警：温度超过阈值或通讯错误累计 > 5 次 */
    uint16_t alarm = 0;
    if (temp > (int32_t) node->regs[REG_ALARM_THRESH]) {
        alarm |= 0x0001;
    }
    if (node->frames_crc_err > 5U) {
        alarm |= 0x0002;
    }
    node->regs[REG_ALARM_BITS] = alarm;
    node->regs[REG_RUN_STATUS] = (alarm != 0U) ? 2 : 1;

    node->regs[REG_FRAME_COUNTER] = (uint16_t) (node->frames_ok & 0xFFFFU);
    node->regs[REG_UPTIME_S] = (uint16_t) (s_uptime_s & 0xFFFFU);
    node->regs[REG_CRC_ERR_COUNT] = (uint16_t) (node->frames_crc_err & 0xFFFFU);
    node->regs[REG_EXCEPTION_COUNT] = (uint16_t) (node->frames_exception & 0xFFFFU);
}
