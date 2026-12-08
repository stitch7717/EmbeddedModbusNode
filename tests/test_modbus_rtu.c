/*
 * test_modbus_rtu.c —— 协议栈单元测试（Unity，主机运行，不需要硬件/仿真器）
 *
 * 覆盖维度：
 *   1. CRC 已知向量
 *   2. 正常读写（0x03 / 0x06 / 0x10）
 *   3. 异常分支（非法功能码、地址越界、数量非法）
 *   4. 帧校验失败与地址不匹配（应当静默不应答）
 *   5. t3.5 判帧（字节流组帧与半帧不触发）
 */
#include <string.h>

#include "unity.h"

#include "modbus_rtu.h"
#include "regs.h"

static mb_node_t node;
static uint8_t   req[MB_MAX_FRAME];
static uint8_t   resp[MB_MAX_FRAME];

void setUp(void)
{
    regs_init(&node);
    memset(req, 0, sizeof(req));
    memset(resp, 0, sizeof(resp));
}

void tearDown(void)
{
}

/* 在 len 个数据字节后追加 CRC，返回总长度 */
static uint16_t with_crc(uint8_t *buf, uint16_t len)
{
    uint16_t crc = mb_crc16(buf, len);
    buf[len] = (uint8_t) (crc & 0xFFU);
    buf[len + 1] = (uint8_t) (crc >> 8);
    return (uint16_t) (len + 2U);
}

/* 构造 FC03 请求 */
static uint16_t build_read(uint8_t addr, uint16_t start, uint16_t qty)
{
    req[0] = addr;
    req[1] = 0x03;
    req[2] = (uint8_t) (start >> 8);
    req[3] = (uint8_t) (start & 0xFFU);
    req[4] = (uint8_t) (qty >> 8);
    req[5] = (uint8_t) (qty & 0xFFU);
    return with_crc(req, 6);
}

/* ---------- 1. CRC ---------- */
static void test_crc_known_vector(void)
{
    /* 01 03 00 00 00 01 的 CRC 应为 0x0A84（低字节 0x84 在前） */
    uint8_t frame[] = {0x01, 0x03, 0x00, 0x00, 0x00, 0x01};
    TEST_ASSERT_EQUAL_HEX16(0x0A84, mb_crc16(frame, sizeof(frame)));
}

/* ---------- 2. 正常读 ---------- */
static void test_read_holding_ok(void)
{
    uint16_t n = build_read(0x01, REG_TEMP_X10, 2);
    uint16_t out = mb_handle(&node, req, n, resp, sizeof(resp));

    TEST_ASSERT_EQUAL_UINT16(9, out);          /* 1+1+1+4+2 */
    TEST_ASSERT_EQUAL_HEX8(0x01, resp[0]);
    TEST_ASSERT_EQUAL_HEX8(0x03, resp[1]);
    TEST_ASSERT_EQUAL_HEX8(0x04, resp[2]);     /* 字节数 = 2 寄存器 × 2 */
    TEST_ASSERT_EQUAL_UINT16(node.regs[REG_TEMP_X10],
                             (uint16_t) ((resp[3] << 8) | resp[4]));
    /* 尾部 CRC 应自洽 */
    uint16_t crc = (uint16_t) (resp[out - 2] | (resp[out - 1] << 8));
    TEST_ASSERT_EQUAL_HEX16(mb_crc16(resp, (uint16_t) (out - 2)), crc);
}

/* ---------- 3. 异常分支 ---------- */
static void test_read_out_of_range(void)
{
    uint16_t n = build_read(0x01, MB_MAX_REG - 1, 4);
    uint16_t out = mb_handle(&node, req, n, resp, sizeof(resp));

    TEST_ASSERT_EQUAL_UINT16(5, out);
    TEST_ASSERT_EQUAL_HEX8(0x83, resp[1]);                 /* 功能码 | 0x80 */
    TEST_ASSERT_EQUAL_HEX8(MB_EX_ILLEGAL_ADDRESS, resp[2]);
}

static void test_read_zero_quantity(void)
{
    uint16_t n = build_read(0x01, 0, 0);
    uint16_t out = mb_handle(&node, req, n, resp, sizeof(resp));

    TEST_ASSERT_EQUAL_UINT16(5, out);
    TEST_ASSERT_EQUAL_HEX8(MB_EX_ILLEGAL_VALUE, resp[2]);
}

static void test_illegal_function(void)
{
    req[0] = 0x01;
    req[1] = 0x01;   /* 读线圈，本从站不支持 */
    req[2] = 0x00;
    req[3] = 0x00;
    req[4] = 0x00;
    req[5] = 0x01;
    uint16_t n = with_crc(req, 6);
    uint16_t out = mb_handle(&node, req, n, resp, sizeof(resp));

    TEST_ASSERT_EQUAL_UINT16(5, out);
    TEST_ASSERT_EQUAL_HEX8(0x81, resp[1]);
    TEST_ASSERT_EQUAL_HEX8(MB_EX_ILLEGAL_FUNCTION, resp[2]);
}

/* ---------- 4. 静默丢弃 ---------- */
static void test_bad_crc_silent(void)
{
    uint16_t n = build_read(0x01, 0, 1);
    req[n - 1] ^= 0xFF;                      /* 破坏 CRC 高字节 */
    uint16_t out = mb_handle(&node, req, n, resp, sizeof(resp));

    TEST_ASSERT_EQUAL_UINT16(0, out);
    TEST_ASSERT_EQUAL_UINT32(1, node.frames_crc_err);
}

static void test_wrong_address_silent(void)
{
    uint16_t n = build_read(0x09, 0, 1);     /* 从站地址是 1 */
    uint16_t out = mb_handle(&node, req, n, resp, sizeof(resp));
    TEST_ASSERT_EQUAL_UINT16(0, out);
}

static void test_short_frame_silent(void)
{
    uint16_t out = mb_handle(&node, req, 3, resp, sizeof(resp));
    TEST_ASSERT_EQUAL_UINT16(0, out);
}

/* ---------- 5. 写单个 / 写多个 ---------- */
static void test_write_single_roundtrip(void)
{
    req[0] = 0x01;
    req[1] = 0x06;
    req[2] = 0x00;
    req[3] = (uint8_t) REG_SETPOINT_TEMP;
    req[4] = 0x01;
    req[5] = 0x2C;                            /* 300 → 30.0℃ */
    uint16_t n = with_crc(req, 6);
    uint16_t out = mb_handle(&node, req, n, resp, sizeof(resp));

    TEST_ASSERT_EQUAL_UINT16(8, out);
    TEST_ASSERT_EQUAL_UINT16(300, node.regs[REG_SETPOINT_TEMP]);

    /* 回读确认 */
    n = build_read(0x01, REG_SETPOINT_TEMP, 1);
    out = mb_handle(&node, req, n, resp, sizeof(resp));
    TEST_ASSERT_EQUAL_UINT16(300, (uint16_t) ((resp[3] << 8) | resp[4]));
}

static void test_write_multiple_roundtrip(void)
{
    req[0] = 0x01;
    req[1] = 0x10;
    req[2] = 0x00;
    req[3] = (uint8_t) REG_SETPOINT_TEMP;
    req[4] = 0x00;
    req[5] = 0x02;                            /* 写 2 个 */
    req[6] = 0x04;                            /* 4 字节 */
    req[7] = 0x01;
    req[8] = 0x18;                            /* 280 */
    req[9] = 0x02;
    req[10] = 0x30;                           /* 560 */
    uint16_t n = with_crc(req, 11);
    uint16_t out = mb_handle(&node, req, n, resp, sizeof(resp));

    TEST_ASSERT_EQUAL_UINT16(8, out);
    TEST_ASSERT_EQUAL_HEX8(0x10, resp[1]);
    TEST_ASSERT_EQUAL_UINT16(280, node.regs[REG_SETPOINT_TEMP]);
    TEST_ASSERT_EQUAL_UINT16(560, node.regs[REG_SETPOINT_HUMI]);
}

static void test_write_multiple_count_mismatch(void)
{
    req[0] = 0x01;
    req[1] = 0x10;
    req[2] = 0x00;
    req[3] = (uint8_t) REG_SETPOINT_TEMP;
    req[4] = 0x00;
    req[5] = 0x02;                            /* 声明写 2 个 */
    req[6] = 0x02;                            /* 但只给 1 个寄存器的字节数 */
    req[7] = 0x01;
    req[8] = 0x18;
    uint16_t n = with_crc(req, 9);
    uint16_t out = mb_handle(&node, req, n, resp, sizeof(resp));

    TEST_ASSERT_EQUAL_UINT16(5, out);
    TEST_ASSERT_EQUAL_HEX8(MB_EX_ILLEGAL_VALUE, resp[2]);
    /* 半写保护：不应留下被改写的值 */
    TEST_ASSERT_EQUAL_UINT16(240, node.regs[REG_SETPOINT_TEMP]);
}

/* ---------- 6. 广播不应答 ---------- */
static void test_broadcast_no_response(void)
{
    req[0] = 0x00;
    req[1] = 0x06;
    req[2] = 0x00;
    req[3] = (uint8_t) REG_SETPOINT_HUMI;
    req[4] = 0x02;
    req[5] = 0x26;                            /* 550 */
    uint16_t n = with_crc(req, 6);
    uint16_t out = mb_handle(&node, req, n, resp, sizeof(resp));

    TEST_ASSERT_EQUAL_UINT16(0, out);
    TEST_ASSERT_EQUAL_UINT16(550, node.regs[REG_SETPOINT_HUMI]);
}

/* ---------- 7. t3.5 判帧 ---------- */
static void test_framing_by_silence(void)
{
    mb_rx_t rx;
    mb_rx_init(&rx);

    const uint8_t frame[] = {0x01, 0x03, 0x00, 0x00, 0x00, 0x01, 0x84, 0x0A};
    for (uint16_t i = 0; i < sizeof(frame); i++) {
        mb_rx_feed(&rx, frame[i], 1000U + i);
        TEST_ASSERT_FALSE(mb_rx_expired(&rx, 1000U + i));   /* 字节连续到达，还没到 t3.5 */
    }
    TEST_ASSERT_EQUAL_UINT16(sizeof(frame), rx.len);
    /* 静默 4ms 后判定成帧 */
    TEST_ASSERT_TRUE(mb_rx_expired(&rx, 1000U + sizeof(frame) + 4U));

    mb_rx_reset(&rx);
    TEST_ASSERT_EQUAL_UINT16(0, rx.len);
    TEST_ASSERT_FALSE(mb_rx_expired(&rx, 9999U));
}

static void test_framing_rejects_overlong(void)
{
    mb_rx_t rx;
    mb_rx_init(&rx);
    for (uint16_t i = 0; i < MB_MAX_FRAME + 10U; i++) {
        mb_rx_feed(&rx, 0xAA, i);
    }
    TEST_ASSERT_TRUE(rx.len <= MB_MAX_FRAME);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_crc_known_vector);
    RUN_TEST(test_read_holding_ok);
    RUN_TEST(test_read_out_of_range);
    RUN_TEST(test_read_zero_quantity);
    RUN_TEST(test_illegal_function);
    RUN_TEST(test_bad_crc_silent);
    RUN_TEST(test_wrong_address_silent);
    RUN_TEST(test_short_frame_silent);
    RUN_TEST(test_write_single_roundtrip);
    RUN_TEST(test_write_multiple_roundtrip);
    RUN_TEST(test_write_multiple_count_mismatch);
    RUN_TEST(test_broadcast_no_response);
    RUN_TEST(test_framing_by_silence);
    RUN_TEST(test_framing_rejects_overlong);
    return UNITY_END();
}
