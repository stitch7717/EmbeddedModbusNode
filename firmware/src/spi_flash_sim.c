/*
 * spi_flash_sim.c —— SPI NOR Flash 设备模型实现
 *
 * 实现方式：一次 xfer 就是「拉低 CS 到拉高 CS」的完整周期，函数内部用索引
 * 顺序解析命令 → 地址 → 数据，和真实器件的字节流时序一致。
 * 因此同一套解析代码在上真机时可以直接复用（把 tx/rx 换成 SSI0 的收发缓冲）。
 */
#include "spi_flash_sim.h"

#include <string.h>

#define CMD_READ_ID        0x9FU
#define CMD_READ_STATUS    0x05U
#define CMD_WRITE_ENABLE   0x06U
#define CMD_READ_DATA      0x03U
#define CMD_PAGE_PROGRAM   0x02U
#define CMD_SECTOR_ERASE   0x20U

void spi_flash_init(spi_flash_t *dev)
{
    memset(dev->mem, 0xFF, sizeof(dev->mem));   /* NOR Flash 擦除后为 0xFF */
    dev->status = 0;
    dev->addr = 0;
    dev->cmd = 0;
    dev->write_protect_violations = 0;
    dev->page_wraps = 0;
}

static void put_id_bytes(uint32_t id, uint8_t out[3])
{
    out[0] = (uint8_t) ((id >> 16) & 0xFFU);
    out[1] = (uint8_t) ((id >> 8) & 0xFFU);
    out[2] = (uint8_t) (id & 0xFFU);
}

bus_status_t spi_flash_xfer(spi_flash_t *dev, const uint8_t *tx, uint8_t *rx, uint16_t len)
{
    if (dev == NULL || tx == NULL || rx == NULL || len == 0U) {
        return BUS_ERR_PARAM;
    }
    /* 单次片选周期不可能超过「命令+地址+整页数据」的长度；超过说明上层算错了长度，
     * 继续解析会越界读 tx 缓冲（实测会直接段错误），必须在这里拦住。 */
    if (len > FLASH_PAGE_SIZE + 4U) {
        return BUS_ERR_PARAM;
    }

    memset(rx, 0, len);

    uint8_t cmd = tx[0];
    dev->cmd = cmd;
    uint16_t i = 1;                     /* 从命令字节之后开始解析 */

    switch (cmd) {
        case CMD_READ_ID: {
            uint8_t id[3];
            put_id_bytes(FLASH_JEDEC_ID, id);
            for (uint8_t k = 0; k < 3U && i < len; k++, i++) {
                rx[i] = id[k];
            }
            break;
        }

        case CMD_READ_STATUS:
            if (i < len) {
                rx[i++] = dev->status;
            }
            break;

        case CMD_WRITE_ENABLE:
            dev->status |= FLASH_STATUS_WEL;
            break;

        case CMD_READ_DATA: {
            if (len < 4U) {
                return BUS_ERR_PARAM;   /* 命令 + 2 字节地址 + 至少 1 字节数据 */
            }
            dev->addr = (uint16_t) ((tx[1] << 8) | tx[2]);
            i = 3;
            while (i < len) {
                rx[i] = dev->mem[dev->addr % FLASH_SIZE];
                dev->addr = (uint16_t) ((dev->addr + 1U) % FLASH_SIZE);
                i++;
            }
            break;
        }

        case CMD_PAGE_PROGRAM: {
            if (len < 4U) {
                return BUS_ERR_PARAM;
            }
            if ((dev->status & FLASH_STATUS_WEL) == 0U) {
                dev->write_protect_violations++;
                dev->status |= FLASH_STATUS_WP;
                return BUS_OK;          /* 器件行为：静默忽略，不报错 */
            }
            uint16_t addr = (uint16_t) ((tx[1] << 8) | tx[2]);
            uint16_t page_start = (uint16_t) (addr & ~(FLASH_PAGE_SIZE - 1U));
            i = 3;
            while (i < len) {
                uint16_t offset = (uint16_t) ((addr - page_start) & (FLASH_PAGE_SIZE - 1U));
                if (offset == 0U && addr != page_start) {
                    dev->page_wraps++;  /* 走到页尾后回卷，真实器件也是这样 */
                }
                dev->mem[page_start + offset] = tx[i];
                addr++;
                i++;
            }
            dev->status &= (uint8_t) ~FLASH_STATUS_WEL;   /* 编程结束自动清 WEL */
            break;
        }

        case CMD_SECTOR_ERASE: {
            if (len < 4U) {
                return BUS_ERR_PARAM;
            }
            if ((dev->status & FLASH_STATUS_WEL) == 0U) {
                dev->write_protect_violations++;
                dev->status |= FLASH_STATUS_WP;
                return BUS_OK;
            }
            dev->addr = (uint16_t) ((tx[1] << 8) | tx[2]);
            uint16_t sector_start = (uint16_t) (dev->addr & ~(FLASH_SECTOR_SIZE - 1U));
            memset(&dev->mem[sector_start % FLASH_SIZE], 0xFF, FLASH_SECTOR_SIZE);
            dev->status &= (uint8_t) ~FLASH_STATUS_WEL;
            break;
        }

        default:
            /* 未知命令：器件不响应任何数据（rx 保持 0） */
            break;
    }

    return BUS_OK;
}

uint32_t spi_flash_read_jedec_id(spi_flash_t *dev)
{
    uint8_t tx[4] = {CMD_READ_ID, 0, 0, 0};
    uint8_t rx[4] = {0};
    if (spi_flash_xfer(dev, tx, rx, sizeof(tx)) != BUS_OK) {
        return 0;
    }
    return ((uint32_t) rx[1] << 16) | ((uint32_t) rx[2] << 8) | rx[3];
}

uint8_t spi_flash_read_status(spi_flash_t *dev)
{
    uint8_t tx[2] = {CMD_READ_STATUS, 0};
    uint8_t rx[2] = {0};
    if (spi_flash_xfer(dev, tx, rx, sizeof(tx)) != BUS_OK) {
        return 0;
    }
    return rx[1];
}

bus_status_t spi_flash_read(spi_flash_t *dev, uint16_t addr, uint8_t *out, uint16_t len)
{
    if (out == NULL || len == 0U) {
        return BUS_ERR_PARAM;
    }
    uint16_t total = (uint16_t) (3U + len);
    uint8_t tx[FLASH_PAGE_SIZE + 4] = {0};
    uint8_t rx[FLASH_PAGE_SIZE + 4] = {0};
    if (total > sizeof(tx)) {
        return BUS_ERR_PARAM;
    }
    tx[0] = CMD_READ_DATA;
    tx[1] = (uint8_t) (addr >> 8);
    tx[2] = (uint8_t) (addr & 0xFFU);
    bus_status_t st = spi_flash_xfer(dev, tx, rx, total);
    if (st == BUS_OK) {
        memcpy(out, &rx[3], len);
    }
    return st;
}

bus_status_t spi_flash_write_enable(spi_flash_t *dev)
{
    uint8_t tx[1] = {CMD_WRITE_ENABLE};
    uint8_t rx[1] = {0};
    return spi_flash_xfer(dev, tx, rx, 1);
}

bus_status_t spi_flash_page_program(spi_flash_t *dev, uint16_t addr, const uint8_t *data, uint16_t len)
{
    if (data == NULL || len == 0U || len > FLASH_PAGE_SIZE) {
        return BUS_ERR_PARAM;
    }
    uint16_t total = (uint16_t) (3U + len);
    uint8_t tx[FLASH_PAGE_SIZE + 4] = {0};
    uint8_t rx[FLASH_PAGE_SIZE + 4] = {0};
    tx[0] = CMD_PAGE_PROGRAM;
    tx[1] = (uint8_t) (addr >> 8);
    tx[2] = (uint8_t) (addr & 0xFFU);
    memcpy(&tx[3], data, len);
    return spi_flash_xfer(dev, tx, rx, total);
}

bus_status_t spi_flash_sector_erase(spi_flash_t *dev, uint16_t addr)
{
    uint8_t tx[4] = {CMD_SECTOR_ERASE, (uint8_t) (addr >> 8), (uint8_t) (addr & 0xFFU), 0};
    uint8_t rx[4] = {0};
    return spi_flash_xfer(dev, tx, rx, sizeof(tx));
}
