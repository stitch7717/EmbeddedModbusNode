/*
 * test_bus_devices.c —— SPI Flash / I2C 温度传感器的设备模型单元测试
 *
 * 这些用例的价值在于：没有示波器、没有逻辑分析仪、没有硬件的情况下，
 * 也能把「命令解析、地址边界、写保护、页回卷、指针自增、NACK」这些
 * 真实调试中最容易出错的点固定下来，改代码时立刻能发现回归。
 */
#include <stdio.h>
#include <string.h>

#include "unity.h"

#include "bus.h"
#include "i2c_temp_sim.h"
#include "spi_flash_sim.h"

static spi_flash_t flash;
static i2c_temp_t  sensor;

void setUp(void)
{
    spi_flash_init(&flash);
    i2c_temp_init(&sensor, I2C_TEMP_ADDR_DEFAULT);
}

void tearDown(void)
{
}

/* ---------------- SPI Flash ---------------- */

static void test_flash_jedec_id(void)
{
    TEST_ASSERT_EQUAL_HEX32(FLASH_JEDEC_ID & 0x00FFFFFFU,
                            spi_flash_read_jedec_id(&flash) & 0x00FFFFFFU);
}

static void test_flash_erased_is_ff(void)
{
    uint8_t buf[8];
    TEST_ASSERT_EQUAL(BUS_OK, spi_flash_read(&flash, 0, buf, sizeof(buf)));
    for (uint8_t i = 0; i < sizeof(buf); i++) {
        TEST_ASSERT_EQUAL_HEX8(0xFF, buf[i]);
    }
}

static void test_flash_program_and_read_back(void)
{
    const uint8_t data[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
    TEST_ASSERT_EQUAL(BUS_OK, spi_flash_write_enable(&flash));
    TEST_ASSERT_EQUAL(BUS_OK, spi_flash_page_program(&flash, 0x10, data, sizeof(data)));

    uint8_t out[6] = {0};
    TEST_ASSERT_EQUAL(BUS_OK, spi_flash_read(&flash, 0x10, out, sizeof(out)));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(data, out, sizeof(data));

    /* 编程结束后 WEL 应自动清零 */
    TEST_ASSERT_EQUAL_HEX8(0, spi_flash_read_status(&flash) & FLASH_STATUS_WEL);
}

static void test_flash_program_without_wren_is_ignored(void)
{
    const uint8_t data[2] = {0xAA, 0xBB};
    TEST_ASSERT_EQUAL(BUS_OK, spi_flash_page_program(&flash, 0x00, data, sizeof(data)));

    TEST_ASSERT_EQUAL_UINT32(1, flash.write_protect_violations);
    TEST_ASSERT_TRUE((spi_flash_read_status(&flash) & FLASH_STATUS_WP) != 0);

    uint8_t out[2] = {0};
    spi_flash_read(&flash, 0x00, out, sizeof(out));
    TEST_ASSERT_EQUAL_HEX8(0xFF, out[0]);      /* 内容未被改写 */
    TEST_ASSERT_EQUAL_HEX8(0xFF, out[1]);
}

static void test_flash_page_wrap(void)
{
    /* 从页内偏移 0xF0 开始写 0x20 字节：超出页尾的部分应回卷到页首 */
    uint8_t data[0x20];
    for (uint8_t i = 0; i < sizeof(data); i++) {
        data[i] = (uint8_t) (0xC0 + i);
    }
    spi_flash_write_enable(&flash);
    TEST_ASSERT_EQUAL(BUS_OK, spi_flash_page_program(&flash, 0xF0, data, sizeof(data)));
    TEST_ASSERT_EQUAL_UINT32(1, flash.page_wraps);

    uint8_t out[2] = {0};
    spi_flash_read(&flash, 0x00, out, 2);
    TEST_ASSERT_EQUAL_HEX8(data[0x10], out[0]);   /* 回卷到页首的两字节 */
    TEST_ASSERT_EQUAL_HEX8(data[0x11], out[1]);
}

static void test_flash_sector_erase(void)
{
    const uint8_t data[4] = {1, 2, 3, 4};
    spi_flash_write_enable(&flash);
    spi_flash_page_program(&flash, 0x200, data, sizeof(data));

    spi_flash_write_enable(&flash);
    TEST_ASSERT_EQUAL(BUS_OK, spi_flash_sector_erase(&flash, 0x200));

    uint8_t out[4] = {0};
    spi_flash_read(&flash, 0x200, out, sizeof(out));
    for (uint8_t i = 0; i < sizeof(out); i++) {
        TEST_ASSERT_EQUAL_HEX8(0xFF, out[i]);
    }

    /* 擦除不能影响相邻扇区 */
    spi_flash_write_enable(&flash);
    spi_flash_page_program(&flash, 0x400, data, sizeof(data));
    spi_flash_write_enable(&flash);
    spi_flash_sector_erase(&flash, 0x200);
    uint8_t keep[4] = {0};
    spi_flash_read(&flash, 0x400, keep, sizeof(keep));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(data, keep, sizeof(data));
}

static void test_flash_unknown_command_is_silent(void)
{
    uint8_t tx[4] = {0x7E, 0, 0, 0};
    uint8_t rx[4] = {0xEE, 0xEE, 0xEE, 0xEE};
    TEST_ASSERT_EQUAL(BUS_OK, spi_flash_xfer(&flash, tx, rx, sizeof(tx)));
    TEST_ASSERT_EQUAL_HEX8(0, rx[1]);
    TEST_ASSERT_EQUAL_HEX8(0, rx[2]);
}

static void test_flash_xfer_rejects_null(void)
{
    uint8_t buf[4] = {0};
    TEST_ASSERT_EQUAL(BUS_ERR_PARAM, spi_flash_xfer(&flash, NULL, buf, 4));
    TEST_ASSERT_EQUAL(BUS_ERR_PARAM, spi_flash_xfer(&flash, buf, NULL, 4));
    TEST_ASSERT_EQUAL(BUS_ERR_PARAM, spi_flash_xfer(&flash, buf, buf, (uint16_t) sizeof(buf) + 300));
}

/* ---------------- I2C 温度传感器 ---------------- */

static void test_i2c_default_temperature(void)
{
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 25.0f, i2c_temp_get_celsius(&sensor));
}

static void test_i2c_address_mismatch_nacks(void)
{
    uint8_t ptr[1] = {I2C_TEMP_REG_TEMP};
    uint8_t rx[2] = {0};
    TEST_ASSERT_EQUAL(BUS_ERR_NACK,
                      i2c_temp_read(&sensor, I2C_TEMP_ADDR_DEFAULT + 1, rx, sizeof(rx)));
    TEST_ASSERT_EQUAL(BUS_ERR_NACK,
                      i2c_temp_write(&sensor, I2C_TEMP_ADDR_DEFAULT + 1, ptr, 1));
    TEST_ASSERT_EQUAL_UINT32(2, sensor.nacks);
}

static void test_i2c_temperature_roundtrip(void)
{
    const float cases[] = {-5.5f, 0.0f, 25.0f, 73.25f, 125.0f};
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        i2c_temp_set_celsius(&sensor, cases[i]);
        TEST_ASSERT_FLOAT_WITHIN(0.07f, cases[i], i2c_temp_get_celsius(&sensor));
    }
}

static void test_i2c_read_pointer_autoincrement(void)
{
    /* 指针指向温度寄存器后，连续读 4 字节应当依次是 温度(2B) + 配置(2B) */
    uint8_t ptr[1] = {I2C_TEMP_REG_TEMP};
    TEST_ASSERT_EQUAL(BUS_OK, i2c_temp_write(&sensor, I2C_TEMP_ADDR_DEFAULT, ptr, 1));

    uint8_t rx[4] = {0};
    TEST_ASSERT_EQUAL(BUS_OK, i2c_temp_read(&sensor, I2C_TEMP_ADDR_DEFAULT, rx, sizeof(rx)));
    TEST_ASSERT_EQUAL_HEX8(sensor.regs[I2C_TEMP_REG_TEMP][0], rx[0]);
    TEST_ASSERT_EQUAL_HEX8(sensor.regs[I2C_TEMP_REG_TEMP][1], rx[1]);
    TEST_ASSERT_EQUAL_HEX8(sensor.regs[I2C_TEMP_REG_CONFIG][0], rx[2]);
    TEST_ASSERT_EQUAL_HEX8(sensor.regs[I2C_TEMP_REG_CONFIG][1], rx[3]);
}

static void test_i2c_write_config_register(void)
{
    /* [指针=CONFIG, 0x12, 0x34] → 配置寄存器应被写成 0x1234 */
    const uint8_t tx[3] = {I2C_TEMP_REG_CONFIG, 0x12, 0x34};
    TEST_ASSERT_EQUAL(BUS_OK, i2c_temp_write(&sensor, I2C_TEMP_ADDR_DEFAULT, tx, sizeof(tx)));
    TEST_ASSERT_EQUAL_HEX8(0x12, sensor.regs[I2C_TEMP_REG_CONFIG][0]);
    TEST_ASSERT_EQUAL_HEX8(0x34, sensor.regs[I2C_TEMP_REG_CONFIG][1]);

    /* 读回 */
    uint8_t ptr[1] = {I2C_TEMP_REG_CONFIG};
    i2c_temp_write(&sensor, I2C_TEMP_ADDR_DEFAULT, ptr, 1);
    uint8_t rx[2] = {0};
    i2c_temp_read(&sensor, I2C_TEMP_ADDR_DEFAULT, rx, sizeof(rx));
    TEST_ASSERT_EQUAL_HEX8(0x12, rx[0]);
    TEST_ASSERT_EQUAL_HEX8(0x34, rx[1]);
}

static void test_i2c_bad_pointer_wraps(void)
{
    /* 指针寄存器只有 4 个，写 0x07 应当回卷到 0x03 而不是越界 */
    const uint8_t tx[1] = {0x07};
    TEST_ASSERT_EQUAL(BUS_OK, i2c_temp_write(&sensor, I2C_TEMP_ADDR_DEFAULT, tx, 1));
    TEST_ASSERT_EQUAL_UINT8(I2C_TEMP_REG_THIGH, sensor.ptr);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_flash_jedec_id);
    RUN_TEST(test_flash_erased_is_ff);
    RUN_TEST(test_flash_program_and_read_back);
    RUN_TEST(test_flash_program_without_wren_is_ignored);
    RUN_TEST(test_flash_page_wrap);
    RUN_TEST(test_flash_sector_erase);
    RUN_TEST(test_flash_unknown_command_is_silent);
    RUN_TEST(test_flash_xfer_rejects_null);
    RUN_TEST(test_i2c_default_temperature);
    RUN_TEST(test_i2c_address_mismatch_nacks);
    RUN_TEST(test_i2c_temperature_roundtrip);
    RUN_TEST(test_i2c_read_pointer_autoincrement);
    RUN_TEST(test_i2c_write_config_register);
    RUN_TEST(test_i2c_bad_pointer_wraps);
    return UNITY_END();
}
