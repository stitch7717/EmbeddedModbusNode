/*
 * spi_flash_sim.h —— SPI NOR Flash 设备模型（对标 25X040 / W25Q16 的命令集）
 *
 * 只实现采集节点真正会用到的命令：
 *   0x9F 读 JEDEC ID      0x05 读状态寄存器   0x06 写使能
 *   0x03 读数据           0x02 页编程         0x20 扇区擦除
 *
 * 关键行为都按真实器件建模：
 *   - 写操作前必须 WREN，否则忽略并计入写保护次数；
 *   - 页编程不能跨页（256 字节页），跨页自动回卷；
 *   - 擦除需要时间，模型里用「忙」状态位表示，读状态可观察。
 */
#ifndef SPI_FLASH_SIM_H
#define SPI_FLASH_SIM_H

#include <stdint.h>

#include "bus.h"

#define FLASH_SIZE          4096U      /* 4KB，够存标定参数，模型不必做大 */
#define FLASH_PAGE_SIZE     256U
#define FLASH_SECTOR_SIZE   1024U
#define FLASH_JEDEC_ID      0x00EF4014U /*  Winbond 兼容 ID，仅用于标识 */
#define FLASH_STATUS_BUSY   0x01U
#define FLASH_STATUS_WEL    0x02U
#define FLASH_STATUS_WP     0x04U      /* 模型自加的写保护违规标记 */

typedef struct {
    uint8_t  mem[FLASH_SIZE];
    uint8_t  status;
    uint16_t addr;          /* 当前读/写地址指针 */
    uint8_t  cmd;           /* 正在执行的命令 */
    uint32_t write_protect_violations;   /* 未 WREN 就写/擦的次数 */
    uint32_t page_wraps;                 /* 跨页回卷次数，用于验证边界 */
} spi_flash_t;

void spi_flash_init(spi_flash_t *dev);

/**
 * 一次片选周期内的全双工传输：tx 逐字节发出，设备响应写入 rx。
 * @param len 本次传输字节数（含命令、地址、数据）
 */
bus_status_t spi_flash_xfer(spi_flash_t *dev, const uint8_t *tx, uint8_t *rx, uint16_t len);

/* 便捷封装：按命令组装一次完整传输，供上层业务与测试使用 */
uint32_t spi_flash_read_jedec_id(spi_flash_t *dev);
bus_status_t spi_flash_write_enable(spi_flash_t *dev);
bus_status_t spi_flash_read(spi_flash_t *dev, uint16_t addr, uint8_t *out, uint16_t len);
bus_status_t spi_flash_page_program(spi_flash_t *dev, uint16_t addr, const uint8_t *data, uint16_t len);
bus_status_t spi_flash_sector_erase(spi_flash_t *dev, uint16_t addr);
uint8_t spi_flash_read_status(spi_flash_t *dev);

#endif /* SPI_FLASH_SIM_H */
