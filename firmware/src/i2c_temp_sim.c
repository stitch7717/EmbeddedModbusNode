/*
 * i2c_temp_sim.c —— I2C 温度传感器模型实现
 */
#include "i2c_temp_sim.h"

#include <string.h>

void i2c_temp_init(i2c_temp_t *dev, uint8_t addr7)
{
    memset(dev, 0, sizeof(*dev));
    dev->addr7 = addr7;
    dev->ptr = I2C_TEMP_REG_TEMP;

    /* 默认 25℃：12 位左对齐 → (25 / 0.0625) << 4 = 400 << 4 = 0x1900 */
    dev->regs[I2C_TEMP_REG_TEMP][0] = 0x19;
    dev->regs[I2C_TEMP_REG_TEMP][1] = 0x00;

    /* 配置寄存器：12 位分辨率、连续转换（与 TMP102 上电默认接近） */
    dev->regs[I2C_TEMP_REG_CONFIG][0] = 0x60;
    dev->regs[I2C_TEMP_REG_CONFIG][1] = 0xA0;

    /* 默认告警门限 20℃ / 30℃ */
    dev->regs[I2C_TEMP_REG_TLOW][0] = 0x14;
    dev->regs[I2C_TEMP_REG_TLOW][1] = 0x00;
    dev->regs[I2C_TEMP_REG_THIGH][0] = 0x1E;
    dev->regs[I2C_TEMP_REG_THIGH][1] = 0x00;
}

bus_status_t i2c_temp_write(i2c_temp_t *dev, uint8_t addr7, const uint8_t *tx, uint16_t len)
{
    if (dev == NULL || tx == NULL || len == 0U) {
        return BUS_ERR_PARAM;
    }
    if (addr7 != dev->addr7) {
        dev->nacks++;
        return BUS_ERR_NACK;
    }

    dev->writes++;
    dev->ptr = (uint8_t) (tx[0] % I2C_TEMP_REG_COUNT);

    /* 后续字节写入当前指针指向的寄存器，按字节顺序填 2 字节寄存器 */
    for (uint16_t i = 1; i < len; i++) {
        uint8_t reg = (uint8_t) (dev->ptr % I2C_TEMP_REG_COUNT);
        uint8_t half = (uint8_t) ((i - 1U) % 2U);
        dev->regs[reg][half] = tx[i];
        if (i % 2U == 0U) {
            dev->ptr = (uint8_t) ((dev->ptr + 1U) % I2C_TEMP_REG_COUNT);
        }
    }
    return BUS_OK;
}

bus_status_t i2c_temp_read(i2c_temp_t *dev, uint8_t addr7, uint8_t *rx, uint16_t len)
{
    if (dev == NULL || rx == NULL || len == 0U) {
        return BUS_ERR_PARAM;
    }
    if (addr7 != dev->addr7) {
        dev->nacks++;
        return BUS_ERR_NACK;
    }

    dev->reads++;
    for (uint16_t i = 0; i < len; i++) {
        uint8_t reg = (uint8_t) (dev->ptr % I2C_TEMP_REG_COUNT);
        uint8_t half = (uint8_t) (i % 2U);
        rx[i] = dev->regs[reg][half];
        if (half == 1U) {
            dev->ptr = (uint8_t) ((dev->ptr + 1U) % I2C_TEMP_REG_COUNT);
        }
    }
    return BUS_OK;
}

void i2c_temp_set_celsius(i2c_temp_t *dev, float celsius)
{
    /* 0.0625℃/LSB，12 位左对齐 → raw15_4 = (c / 0.0625) << 4 */
    int32_t raw = (int32_t) (celsius / 0.0625f);
    if (raw > 0x7FFF) {
        raw = 0x7FFF;
    } else if (raw < -0x8000) {
        raw = -0x8000;
    }
    int16_t encoded = (int16_t) (raw << 4);
    dev->regs[I2C_TEMP_REG_TEMP][0] = (uint8_t) ((uint16_t) encoded >> 8);
    dev->regs[I2C_TEMP_REG_TEMP][1] = (uint8_t) ((uint16_t) encoded & 0xFFU);
}

float i2c_temp_get_celsius(const i2c_temp_t *dev)
{
    int16_t encoded = (int16_t) (((uint16_t) dev->regs[I2C_TEMP_REG_TEMP][0] << 8) |
                                 dev->regs[I2C_TEMP_REG_TEMP][1]);
    return (float) (encoded >> 4) * 0.0625f;
}
