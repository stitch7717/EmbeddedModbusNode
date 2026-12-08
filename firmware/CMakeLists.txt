cmake_minimum_required(VERSION 3.21)

project(modbus_node LANGUAGES C ASM)

set(KERNEL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../vendor/FreeRTOS-Kernel")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# 调试日志开关：打开后 UART 会输出启动横幅与每 5s 一行诊断，
# 但会插进 Modbus 帧流，仅用于本机手动观察，自动化测试必须保持关闭。
option(APP_DEBUG_LOG "启用 UART 调试日志（会干扰 Modbus 帧流）" OFF)

# ---------- 源文件 ----------
# 协议栈与总线设备模型来自独立库（来源：ModbusRTU_Core 仓库，本仓库以 submodule 引入）
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../lib/modbus_core ${CMAKE_BINARY_DIR}/modbus_core)

set(APP_SOURCES
    bsp/startup.c
    src/app_main.c
    src/uart.c
)

set(KERNEL_SOURCES
    ${KERNEL_DIR}/tasks.c
    ${KERNEL_DIR}/queue.c
    ${KERNEL_DIR}/list.c
    ${KERNEL_DIR}/timers.c
    ${KERNEL_DIR}/event_groups.c
    ${KERNEL_DIR}/stream_buffer.c
    ${KERNEL_DIR}/croutine.c
    ${KERNEL_DIR}/portable/GCC/ARM_CM3/port.c
    ${KERNEL_DIR}/portable/MemMang/heap_4.c
)

add_executable(modbus_node.elf ${APP_SOURCES} ${KERNEL_SOURCES})

target_link_libraries(modbus_node.elf PRIVATE modbus_core)

target_include_directories(modbus_node.elf PRIVATE
    include
    src
    ${KERNEL_DIR}/include
    ${KERNEL_DIR}/portable/GCC/ARM_CM3
)

target_compile_options(modbus_node.elf PRIVATE
    -mcpu=cortex-m3
    -mthumb
    -mfloat-abi=soft
    -ffunction-sections
    -fdata-sections
    -fno-common
    -Wall
    -Wextra
    -Wno-unused-parameter
    -Og
    -g3
)

if(APP_DEBUG_LOG)
    target_compile_definitions(modbus_node.elf PRIVATE APP_DEBUG_LOG=1)
endif()

target_link_options(modbus_node.elf PRIVATE
    -mcpu=cortex-m3
    -mthumb
    -T${CMAKE_CURRENT_SOURCE_DIR}/bsp/lm3s6965.ld
    -nostartfiles
    --specs=nosys.specs
    -Wl,--gc-sections
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/modbus_node.map
)

# 生成 bin/hex，方便烧录或对比
add_custom_command(TARGET modbus_node.elf POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:modbus_node.elf> ${CMAKE_CURRENT_BINARY_DIR}/modbus_node.bin
    COMMAND ${CMAKE_OBJCOPY} -O ihex   $<TARGET_FILE:modbus_node.elf> ${CMAKE_CURRENT_BINARY_DIR}/modbus_node.hex
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:modbus_node.elf>
    COMMENT "生成 bin/hex 并打印尺寸"
)
