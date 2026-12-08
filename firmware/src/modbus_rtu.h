/*
 * modbus_rtu.h —— Modbus RTU 从站协议栈（纯 C，不依赖任何硬件）
 *
 * 设计要点：
 *   1. 协议解析与硬件完全解耦，因此可以在 PC 上用 Unity 直接做单元测试，
 *      不需要 QEMU、也不需要真机；
 *   2. 收帧按 RTU 规范的 t3.5 静默间隔判定，由调用方传入毫秒时基；
 *   3. 支持功能码 0x03（读保持寄存器）、0x06（写单个）、0x10（写多个），
 *      其余功能码返回非法功能码异常。
 */
#ifndef MODBUS_RTU_H
#define MODBUS_RTU_H

#include <stdbool.h>
#include <stdint.h>

#define MB_MAX_FRAME   256
#define MB_MAX_REG     64
#define MB_BCAST_ADDR  0x00

/* 异常码（Modbus 规范） */
#define MB_EX_ILLEGAL_FUNCTION   0x01
#define MB_EX_ILLEGAL_ADDRESS    0x02
#define MB_EX_ILLEGAL_VALUE      0x03

typedef struct {
    uint8_t  buf[MB_MAX_FRAME];
    uint16_t len;
    uint32_t last_ms;   /* 上一字节到达时刻，用于 t3.5 判帧 */
    bool     active;    /* 是否处于收帧过程中 */
} mb_rx_t;

typedef struct {
    uint8_t  slave_addr;
    uint16_t regs[MB_MAX_REG];
    uint32_t frames_ok;
    uint32_t frames_crc_err;
    uint32_t frames_exception;
} mb_node_t;

void mb_node_init(mb_node_t *node, uint8_t slave_addr);

void mb_rx_init(mb_rx_t *rx);

/**
 * 送入一个接收字节（只负责缓存，不判帧）。
 */
void mb_rx_feed(mb_rx_t *rx, uint8_t byte, uint32_t now_ms);

/**
 * 判断当前缓冲是否已构成一帧：距最后一个字节已静默 t3.5（按 4ms 取整）。
 * 调用方在判定为真后处理缓冲内容，然后调用 mb_rx_reset()。
 */
bool mb_rx_expired(const mb_rx_t *rx, uint32_t now_ms);

/** 清空接收缓冲（处理完一帧后调用）。 */
void mb_rx_reset(mb_rx_t *rx);

/**
 * 处理一帧请求。
 * @return 需要回送的字节数；0 表示不应答（广播地址、帧非法、CRC 错）。
 */
uint16_t mb_handle(mb_node_t *node, const uint8_t *req, uint16_t req_len,
                   uint8_t *resp, uint16_t resp_cap);

uint16_t mb_crc16(const uint8_t *data, uint16_t len);

#endif /* MODBUS_RTU_H */
