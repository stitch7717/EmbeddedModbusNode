/*
 * regs.h —— 采集节点的寄存器表定义（Modbus 保持寄存器）
 *
 * 地址规划沿用工业设备的习惯：0x0000 起的只读量测区、0x0010 起的可写设定区、
 * 0x0020 起的诊断区。上位机/测试脚本按这张表断言，测试用例与固件共用同一份定义。
 */
#ifndef REGS_H
#define REGS_H

#include <stdint.h>

#include "modbus_rtu.h"

/* 只读量测区 */
#define REG_TEMP_X10        0x0000U  /* 温度 ×10，有符号 */
#define REG_HUMI_X10        0x0001U  /* 湿度 ×10 */
#define REG_VOLT_X100       0x0002U  /* 电压 ×100 */
#define REG_CURR_X100       0x0003U  /* 电流 ×100 */
#define REG_RUN_STATUS      0x0004U  /* 0 停机 / 1 运行 / 2 故障 */
#define REG_ALARM_BITS      0x0005U  /* 告警位图 */
#define REG_FRAME_COUNTER   0x0006U  /* 已处理帧计数（低 16 位） */
#define REG_UPTIME_S        0x0007U  /* 运行秒数（低 16 位） */

/* 可写设定区 */
#define REG_SETPOINT_TEMP   0x0010U
#define REG_SETPOINT_HUMI   0x0011U
#define REG_ALARM_THRESH    0x0012U
#define REG_DEVICE_ADDR     0x0013U

/* 诊断区 */
#define REG_CRC_ERR_COUNT   0x0020U
#define REG_EXCEPTION_COUNT 0x0021U
#define REG_FW_VERSION      0x0022U

/* 总线设备区（SPI Flash / I2C 温度传感器） */
#define REG_FLASH_ID_LOW    0x0030U  /* JEDEC ID 低 16 位 */
#define REG_FLASH_ID_HIGH   0x0031U  /* JEDEC ID 高 8 位 */
#define REG_SENSOR_TEMP_X10 0x0032U  /* I2C 温度 ×10，有符号 */
#define REG_BUS_ERR_COUNT   0x0033U  /* 总线异常（NACK/校验失败）次数 */
#define REG_FLASH_RW_COUNT  0x0034U  /* Flash 读写往返校验成功次数 */

#define FW_VERSION_VALUE    0x0100U  /* v1.0 */

void regs_init(mb_node_t *node);
void regs_tick(mb_node_t *node, uint32_t elapsed_ms);

#endif /* REGS_H */
