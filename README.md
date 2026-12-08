# 无硬件嵌入式 + 工业协议测试工程

一套**不需要任何开发板**就能跑通的嵌入式工程：FreeRTOS 固件跑在 QEMU 上，串口用 TCP 暴露成「虚拟串口线」，上位机用 Python 做 Modbus RTU 自动化测试。

对标简历里的两个岗位：
- 嵌入式软件开发（C/C++、FreeRTOS、UART/SPI/I2C、数据结构）
- 测试开发（工业通讯协议 Modbus/MQTT/TCP-IP、Python 自动化、测试环境工装）

## 目录结构

```
embedded/
├── firmware/                 # 固件：板级驱动 + 业务任务 + 启动代码
│   ├── bsp/                  # 手写中断向量表与链接脚本（不依赖厂商驱动库）
│   ├── include/              # FreeRTOSConfig.h、板级寄存器定义
│   ├── src/                  # UART 驱动、三任务调度、总线任务、主程序
│   └── cmake/                # arm-none-eabi 工具链定义
├── lib/modbus_core/          # 协议栈与设备模型（独立库，git submodule 引入）
│                            # 上游仓库：https://github.com/stitch7717/ModbusRTU_Core
├── tests/                    # 端到端与平台验收
│   ├── test_modbus_e2e.py    # pytest 端到端（QEMU 虚拟串口，16 例）
│   ├── test_protoforge_platform.py  # pytest 平台/工装验收（6 例）
│   ├── test_protoforge_mqtt.py      # pytest MQTT 通道验收（6 例）
│   └── conftest.py           # 自动拉起/关闭 QEMU
├── tools/
│   ├── rtu_client.py         # 零依赖 Modbus RTU over TCP 客户端
│   ├── qemu_node.py          # QEMU 生命周期管理
│   └── protoforge_client.py  # ProtoForge 平台 REST 客户端（建站点/注入故障/读点位）
├── scripts/                  # 编译 / 运行 / 全量测试脚本
└── vendor/                   # 上游开源项目（只读参考，不作为自己的代码）
    ├── FreeRTOS-Kernel/      # FreeRTOS 内核
    ├── FreeRTOS-src/         # 官方 QEMU 演示（LM3S6965 / MPS2），参考用
    ├── Unity/ CMock/         # C 单元测试与 mock 框架
    ├── pymodbus/             # Modbus 协议参考实现（对照用）
    └── ProtoForge/           # 工业协议仿真平台（测试环境工装方向）
```

## 被测对象可以换：固件 or 仿真平台

同一个工程里有两套「被测试的对象」，一套自己写的固件，一套现成的工业协议仿真平台：

| | 固件侧（RTU） | 平台侧（ProtoForge） |
|---|---|---|
| 被测对象 | 自写 Modbus RTU 从站固件，跑在 QEMU 上 | ProtoForge 的虚拟电表设备，Modbus TCP 从站 |
| 驱动方式 | 串口（QEMU 映射成 TCP） | 真实 Modbus TCP（5020 端口） |
| 测试代码 | `tests/test_modbus_e2e.py`（12 例） | `tests/test_protoforge_platform.py`（6 例） |
| 验证内容 | 协议正确性、异常码、CRC、t3.5 判帧、往返时延 | 工装可用性、点位数据活性、故障注入、环境生命周期 |

平台侧的用例重点不是业务，而是**测试工装本身可信不可信**：虚拟设备建得起来吗、点位数据是活的吗、注入漂移故障后数据真的会变吗、停掉协议服务端口会不会真的关。这是测试开发岗最常写的那类代码。

## 这份代码和「抄来的 demo」差在哪

上游 FreeRTOS 的 `CORTEX_LM3S6965_GCC_QEMU` 演示是**内核功能测试**（队列、信号量、定时器各跑一遍，还有 LCD 模拟），跟工业采集节点没有关系。本工程保留了它的移植层与启动思路，其余全部重写：

| 维度 | 上游 demo | 本工程 |
|---|---|---|
| 业务 | 内核特性自测 | 采集节点：量测寄存器 + 设定寄存器 + 告警位）
| 协议 | 无 | 自写 Modbus RTU 从站（0x03/0x06/0x10 + 异常码 + t3.5 判帧）
| 启动代码 | Luminary 驱动库 startup.c | 手写向量表 + .data 搬运 + .bss 清零 |
| 调试输出 | 与业务共用 UART，随便 print | 编译期开关，默认关闭（否则日志会插进 Modbus 帧流）
| 测试 | 无自动化 | Unity 单元测试 14 例 + pytest 端到端 11 例 |
| 并发安全 | 无 | 寄存器表用互斥量保护，并用并发读用例验证

## 寄存器表

| 地址 | 名称 | 读写 | 说明 |
|---|---|---|---|
| 0x0000 | 温度 ×10 | R | 23.5℃ ± 1.5℃，60s 周期 |
| 0x0001 | 湿度 ×10 | R | 55.2% ± 3%，90s 周期 |
| 0x0002 | 电压 ×100 | R | 220V ± 2V |
| 0x0003 | 电流 ×100 | R | 随设定温度变化 |
| 0x0004 | 运行状态 | R | 0 停机 / 1 运行 / 2 故障 |
| 0x0005 | 告警位图 | R | bit0 超温、bit1 通讯错误累计 |
| 0x0006 | 帧计数 | R | 已处理请求数（低 16 位） |
| 0x0010 | 温度设定 | R/W | |
| 0x0011 | 湿度设定 | R/W | |
| 0x0012 | 告警阈值 | R/W | |
| 0x0020 | CRC 错误数 | R | 诊断 |
| 0x0021 | 异常响应数 | R | 诊断 |
| 0x0022 | 固件版本 | R | 0x0100 = v1.0 |
| 0x0030 | Flash ID 低 16 位 | R | SPI NOR 的 JEDEC ID |
| 0x0031 | Flash ID 高 8 位 | R | |
| 0x0032 | 传感器温度 ×10 | R | I2C 温度传感器读数 |
| 0x0033 | 总线错误数 | R | NACK / Flash 校验失败累计 |
| 0x0034 | Flash 往返校验成功数 | R | 每秒 +1，可当心跳看 |

## 三条总线怎么覆盖

| 总线 | 实现方式 | 测试手段 |
|---|---|---|
| **UART** | LM3S6965 UART0 寄存器级轮询驱动 | QEMU 串口映射 TCP → 12 条协议用例 |
| **SPI** | 25X040 兼容 NOR Flash 设备模型（命令/地址/页回卷/写保护/扇区擦除） | Unity 8 条单测 + 端到端读 JEDEC ID、往返校验计数 |
| **I2C** | TMP102 兼容温度传感器模型（指针自增/配置寄存器/NACK） | Unity 6 条单测 + 端到端温度一致性 |

总线设备模型与传输层解耦：`spi_flash_xfer()` / `i2c_temp_read()` 收发的都是「一次完整事务的字节流」，上真机时把这两个调用换成 SSI0/I2C0 寄存器收发即可，设备状态机和测试代码一行不用改。

## 怎么跑

```bash
# 1. 编译固件（arm-none-eabi + CMake + Ninja）
scripts/build_firmware.sh

# 2. 在 QEMU 里跑，串口映射到 tcp://127.0.0.1:5555
scripts/run_qemu.sh

# 3. 另开一个终端跑端到端测试
python -m pytest tests/test_modbus_e2e.py -v

# 4. 跑工业协议仿真平台（ProtoForge）那套验收
scripts/run_protoforge.sh                       # 首次启动会生成管理员密码
scripts/test_protoforge.sh                      # 平台验收 6 例 + MQTT 通道 6 例

# 或者一条命令跑固件侧全部（固件 + 两套单元测试 + 端到端）
scripts/test_all.sh
```

## 拉取依赖

第三方依赖不随仓库分发（仓库里只有自己写的代码），首次克隆后执行：

```bash
# 克隆时带上子模块（协议栈库）
git clone --recursive https://github.com/stitch7717/EmbeddedModbusNode.git
# 已经克隆过的补一下：
git submodule update --init --recursive

# 拉取 FreeRTOS 内核、Unity、ProtoForge 到 vendor/
bash scripts/fetch_deps.sh
```

`vendor/` 里都是上游项目，保留各自的原始许可，改它们之前先看清 license。

## 环境依赖

| 组件 | 版本/来源 | 用途 |
|---|---|---|
| QEMU | winget `SoftwareFreedomConservancy.QEMU` 11.1.0 | 仿真 lm3s6965evb |
| arm-none-eabi-gcc | MSYS2 `mingw-w64-ucrt-x86_64-arm-none-eabi-gcc` | 交叉编译 |
| CMake + Ninja | winget | 构建 |
| Python 3.10+ | 任意 | 上位机测试 |

> 注意：Windows 的「智能应用控制（Smart App Control）」会把未签名的 MSYS2 编译器拦掉，表现为
> `An Application Control policy has blocked this file`。需要在
> 设置 → 隐私和安全性 → Windows 安全中心 → 应用和浏览器控制 → 智能应用控制 中关闭。

## 已知边界（面试要主动说清）

- 串口是 QEMU 的 TCP 模拟，**不是真实 UART 时序**：t3.5 判帧用任务节拍近似（按 `portTICK_PERIOD_MS` 换算成毫秒），真实 9600 波特率下应改为定时器捕获。
- **仿真器时基与真机不一致（实测踩坑）**：QEMU 的 lm3s6965evb 按真实芯片 50MHz 配置后，一个 tick 约 5ms 而非 1ms（5s 墙钟只走 1s 固件时基）。因此协议层不能把 tick 当毫秒用，必须换算；这条也是面试可讲的工程细节。
- **半双工语义**：Modbus RTU 是单主站总线，主站在从站回包期间不应发下一帧。若把多帧在几毫秒内硬塞进串口，从站会按 t3.5 判成一帧、CRC 失败后**静默丢弃**——这是规范行为，不是缺陷。因此端到端用例按「请求→响应」往返设计，不做伪并发。
- UART 用轮询而不是中断：115200 下够用，接真实设备应切中断 + DMA。
- 调试日志默认关闭；`APP_DEBUG_LOG=1 bash scripts/build_firmware.sh` 可编译调试版（UART 会打印启动横幅与诊断行，在 QEMU 慢时基下约 25s 一行）。
- 量测数据是确定性三角波模拟，不是真实传感器。
- 开发板到货后：把 `firmware/bsp/lm3s6965.ld` 换成目标芯片的链接脚本与启动文件，业务代码（协议栈、寄存器表、任务）可原样迁移。

## 验证结果（2026-12-07 实测）

| 环节 | 结果 |
|---|---|
| 固件编译（arm-none-eabi-gcc 16.2，CMake + Ninja） | 通过，text 14.5KB / data 4B / bss 29.1KB |
| Unity 单元测试（主机运行） | **28 / 28 通过**（协议栈 14 + 总线设备 14） |
| QEMU 端到端测试（pytest + 虚拟串口） | **16 / 16 通过**，单次往返 RTT < 10ms |
| ProtoForge 平台验收（REST + Modbus TCP） | **6 / 6 通过** |
| MQTT 通道验收（paho + amqtt Broker） | **6 / 6 通过** |
| 一键全量脚本 `scripts/test_all.sh` | 固件 + 两套单元测试 + 端到端 全绿 |

## 已知边界（ProtoForge 侧）

- ProtoForge **v1.18** 的点位→Modbus 寄存器映射由模板内部配置决定，float32 的字节序/字序需要按设备配置校准。实测**读方向**能对上（voltage_a 地址 0 读到 ~149.8，与平台 API 一致），但**写方向**的点位回写语义不稳定（写入寄存器后平台侧点位值为 0）。
- 因此平台侧用例只断言「工装可用、数据活性、故障注入、环境生命周期」，不写会随版本漂移的寄存器级断言；寄存器读写一致性由自写固件那套用例覆盖（`test_modbus_e2e.py` 里的写单/写多回读）。
- 设备会持久化到数据库，所以用例的设备 ID 带时间戳，避免上一轮的强制值/写入值污染这一轮断言。

## 踩坑记录（面试可直接讲）

1. **智能应用控制拦截未签名编译器**：Windows 的 Smart App Control 会把 MSYS2 的 gcc/arm-none-eabi-gcc 全部拦掉，报 `An Application Control policy has blocked this file`，只能关闭该策略。
2. **qemu 串口一帧会被拆成多个 TCP 段**：上位机若按功能码猜长度读，会读到半帧；正确做法是按「静默间隔」收整帧。
3. **tick 不等于毫秒**：见上文时基说明，直接把 tick 当毫秒会让 t3.5 窗口整体放大 5 倍，表现为连续请求全部被丢。
