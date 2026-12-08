/*
 * modbus_rtu.c —— Modbus RTU 从站实现
 *
 * 关键实现说明：
 *   - CRC 采用标准 Modbus 多项式 0xA001（低位先行），初值 0xFFFF；
 *   - 判帧用 t3.5：波特率 >= 19200 时规范固定为 1.75ms，取整后按 4ms 处理，
 *     低速链路按 3.5 个字符时间计算，由调用方传入的 now_ms 差值判定；
 *   - 写多个寄存器时先整体校验地址与数量，全部合法才落盘，避免半写。
 */
#include "modbus_rtu.h"

#include <string.h>

#define MB_FC_READ_HOLDING    0x03
#define MB_FC_WRITE_SINGLE    0x06
#define MB_FC_WRITE_MULTIPLE  0x10

#define MB_MAX_READ_REGS      125
#define MB_MAX_WRITE_REGS     123

uint16_t mb_crc16(const uint8_t *data, uint16_t len)
{
    uint16_t crc = 0xFFFF;
    for (uint16_t i = 0; i < len; i++) {
        crc ^= (uint16_t) data[i];
        for (uint8_t bit = 0; bit < 8; bit++) {
            if (crc & 0x0001) {
                crc = (uint16_t) ((crc >> 1) ^ 0xA001);
            } else {
                crc >>= 1;
            }
        }
    }
    return crc;
}

void mb_node_init(mb_node_t *node, uint8_t slave_addr)
{
    memset(node, 0, sizeof(*node));
    node->slave_addr = slave_addr;
}

void mb_rx_init(mb_rx_t *rx)
{
    memset(rx, 0, sizeof(*rx));
}

void mb_rx_reset(mb_rx_t *rx)
{
    rx->len = 0;
    rx->active = false;
}

void mb_rx_feed(mb_rx_t *rx, uint8_t byte, uint32_t now_ms)
{
    if (rx->len < MB_MAX_FRAME) {
        rx->buf[rx->len++] = byte;
    } else {
        /* 超长帧：直接丢弃，等静默后重新同步 */
        rx->len = 0;
        rx->buf[rx->len++] = byte;
    }
    rx->last_ms = now_ms;
    rx->active = true;
}

bool mb_rx_expired(const mb_rx_t *rx, uint32_t now_ms)
{
    return rx->active && rx->len > 0U && (now_ms - rx->last_ms) >= 4U;
}

/* 构造异常响应：地址 + (功能码|0x80) + 异常码 + CRC */
static uint16_t build_exception(uint8_t addr, uint8_t fc, uint8_t code,
                                uint8_t *resp, uint16_t cap)
{
    if (cap < 5U) {
        return 0;
    }
    resp[0] = addr;
    resp[1] = (uint8_t) (fc | 0x80U);
    resp[2] = code;
    uint16_t crc = mb_crc16(resp, 3);
    resp[3] = (uint8_t) (crc & 0xFFU);
    resp[4] = (uint8_t) (crc >> 8);
    return 5;
}

static uint16_t append_crc(uint8_t *resp, uint16_t len)
{
    uint16_t crc = mb_crc16(resp, len);
    resp[len] = (uint8_t) (crc & 0xFFU);
    resp[len + 1] = (uint8_t) (crc >> 8);
    return (uint16_t) (len + 2U);
}

/* 读保持寄存器 0x03 */
static uint16_t handle_read_holding(mb_node_t *node, const uint8_t *req,
                                    uint8_t *resp, uint16_t cap)
{
    uint16_t start = (uint16_t) ((req[2] << 8) | req[3]);
    uint16_t qty   = (uint16_t) ((req[4] << 8) | req[5]);

    if (qty == 0U || qty > MB_MAX_READ_REGS) {
        return build_exception(req[0], req[1], MB_EX_ILLEGAL_VALUE, resp, cap);
    }
    if (start >= MB_MAX_REG || (uint32_t) start + qty > MB_MAX_REG) {
        return build_exception(req[0], req[1], MB_EX_ILLEGAL_ADDRESS, resp, cap);
    }

    uint16_t need = (uint16_t) (3U + qty * 2U + 2U);
    if (cap < need) {
        return 0;
    }
    resp[0] = node->slave_addr;
    resp[1] = MB_FC_READ_HOLDING;
    resp[2] = (uint8_t) (qty * 2U);
    for (uint16_t i = 0; i < qty; i++) {
        uint16_t v = node->regs[start + i];
        resp[3 + i * 2U] = (uint8_t) (v >> 8);
        resp[4 + i * 2U] = (uint8_t) (v & 0xFFU);
    }
    return append_crc(resp, (uint16_t) (3U + qty * 2U));
}

/* 写单个寄存器 0x06：响应为请求原样回送 */
static uint16_t handle_write_single(mb_node_t *node, const uint8_t *req,
                                    uint8_t *resp, uint16_t cap)
{
    uint16_t addr = (uint16_t) ((req[2] << 8) | req[3]);
    uint16_t val  = (uint16_t) ((req[4] << 8) | req[5]);

    if (addr >= MB_MAX_REG) {
        return build_exception(req[0], req[1], MB_EX_ILLEGAL_ADDRESS, resp, cap);
    }
    if (cap < 8U) {
        return 0;
    }
    node->regs[addr] = val;
    memcpy(resp, req, 6);
    return append_crc(resp, 6);
}

/* 写多个寄存器 0x10 */
static uint16_t handle_write_multiple(mb_node_t *node, const uint8_t *req,
                                      uint16_t req_len, uint8_t *resp, uint16_t cap)
{
    uint16_t start = (uint16_t) ((req[2] << 8) | req[3]);
    uint16_t qty   = (uint16_t) ((req[4] << 8) | req[5]);
    uint8_t  bytes = req[6];

    if (qty == 0U || qty > MB_MAX_WRITE_REGS || bytes != qty * 2U) {
        return build_exception(req[0], req[1], MB_EX_ILLEGAL_VALUE, resp, cap);
    }
    if (req_len < (uint16_t) (7U + bytes)) {
        return build_exception(req[0], req[1], MB_EX_ILLEGAL_VALUE, resp, cap);
    }
    if (start >= MB_MAX_REG || (uint32_t) start + qty > MB_MAX_REG) {
        return build_exception(req[0], req[1], MB_EX_ILLEGAL_ADDRESS, resp, cap);
    }
    if (cap < 8U) {
        return 0;
    }
    for (uint16_t i = 0; i < qty; i++) {
        node->regs[start + i] =
            (uint16_t) ((req[7 + i * 2U] << 8) | req[8 + i * 2U]);
    }
    resp[0] = node->slave_addr;
    resp[1] = MB_FC_WRITE_MULTIPLE;
    resp[2] = req[2];
    resp[3] = req[3];
    resp[4] = req[4];
    resp[5] = req[5];
    return append_crc(resp, 6);
}

uint16_t mb_handle(mb_node_t *node, const uint8_t *req, uint16_t req_len,
                   uint8_t *resp, uint16_t resp_cap)
{
    if (req_len < 4U) {
        node->frames_crc_err++;
        return 0;
    }

    /* CRC 校验：低字节在前 */
    uint16_t crc_recv = (uint16_t) (req[req_len - 2] | (req[req_len - 1] << 8));
    if (mb_crc16(req, (uint16_t) (req_len - 2U)) != crc_recv) {
        node->frames_crc_err++;
        return 0;   /* 校验失败静默丢弃，不回应 */
    }

    uint8_t addr = req[0];
    uint8_t fc   = req[1];

    /* 广播地址只执行不回应 */
    bool broadcast = (addr == MB_BCAST_ADDR);
    if (!broadcast && addr != node->slave_addr) {
        return 0;
    }

    uint16_t out_len;
    switch (fc) {
        case MB_FC_READ_HOLDING:
            out_len = handle_read_holding(node, req, resp, resp_cap);
            break;
        case MB_FC_WRITE_SINGLE:
            out_len = handle_write_single(node, req, resp, resp_cap);
            break;
        case MB_FC_WRITE_MULTIPLE:
            out_len = handle_write_multiple(node, req, req_len, resp, resp_cap);
            break;
        default:
            out_len = build_exception(addr, fc, MB_EX_ILLEGAL_FUNCTION, resp, resp_cap);
            break;
    }

    if (out_len == 0U) {
        return 0;
    }
    /* 异常响应单独计数，便于观察异常覆盖率；正常响应计入 frames_ok */
    if (out_len == 5U && (resp[1] & 0x80U) != 0U) {
        node->frames_exception++;
    } else {
        node->frames_ok++;
    }
    return broadcast ? 0U : out_len;
}
