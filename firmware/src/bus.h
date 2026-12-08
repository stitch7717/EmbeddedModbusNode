/*
 * bus.h —— 总线设备的传输抽象
 *
 * 设计意图：把「设备协议」和「总线时序」拆开。
 *   - spi_flash_sim.c / i2c_temp_sim.c 只实现设备侧命令状态机，
 *     输入输出都是一次完整的片选周期（SPI）或一次寄存器事务（I2C）；
 *   - 上真机时只需把调用点换成 SSI0/I2C0 的寄存器收发，
 *     设备模型和业务代码一行不用改。
 *
 * 这样做的实际收益：现在没有硬件也能用 Unity 把设备协议、边界条件跑透；
 * 等开发板到了只替换传输层，不用重写协议逻辑（面试可以讲这个分层）。
 */
#ifndef BUS_H
#define BUS_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    BUS_OK = 0,
    BUS_ERR_PARAM,      /* 参数非法（空指针、长度越界） */
    BUS_ERR_NACK,       /* I2C 从机未应答 */
    BUS_ERR_TIMEOUT     /* 总线超时/设备无响应 */
} bus_status_t;

#endif /* BUS_H */
