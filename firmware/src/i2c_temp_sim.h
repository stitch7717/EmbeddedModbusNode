/*
 * i2c_temp_sim.h —— I2C 数字温度传感器设备模型（对标 TMP102 / LM75）
 *
 * 事务语义与真实器件一致：
 *   写：[pointer] 或 [pointer, data...]     —— 先设寄存器指针，再写配置寄存器
 *   读：[pointer] 之后连续读 N 字节，指针自增、到末尾回卷
 *   地址不匹配 → 从机不应答（NACK），计入 nacks，便于测试总线异常处理
 *
 * 温度寄存器按 TMP102 的格式：12 位、左对齐、0.0625℃/LSB。
 */
#ifndef I2C_TEMP_SIM_H
#define I2C_TEMP_SIM_H

#include <stdint.h>

#include "bus.h"

#define I2C_TEMP_ADDR_DEFAULT   0x48U
#define I2C_TEMP_REG_TEMP       0x00U
#define I2C_TEMP_REG_CONFIG     0x01U
#define I2C_TEMP_REG_TLOW       0x02U
#define I2C_TEMP_REG_THIGH      0x03U
#define I2C_TEMP_REG_COUNT      4U

typedef struct {
    uint8_t  addr7;
    uint8_t  ptr;                       /* 当前寄存器指针 */
    uint8_t  regs[I2C_TEMP_REG_COUNT][2];
    uint32_t nacks;                     /* 地址不匹配次数 */
    uint32_t reads;
    uint32_t writes;
} i2c_temp_t;

void i2c_temp_init(i2c_temp_t *dev, uint8_t addr7);

/** 主机写事务：tx[0] 为寄存器指针，其余字节写入对应寄存器。 */
bus_status_t i2c_temp_write(i2c_temp_t *dev, uint8_t addr7, const uint8_t *tx, uint16_t len);

/** 主机读事务：从当前指针开始读 len 字节，指针自增回卷。 */
bus_status_t i2c_temp_read(i2c_temp_t *dev, uint8_t addr7, uint8_t *rx, uint16_t len);

/** 设置温度（℃），内部按 TMP102 的 12 位格式编码。 */
void i2c_temp_set_celsius(i2c_temp_t *dev, float celsius);

/** 读回温度（℃），用于验证编码/解码是否对称。 */
float i2c_temp_get_celsius(const i2c_temp_t *dev);

#endif /* I2C_TEMP_SIM_H */
