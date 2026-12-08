cmake_minimum_required(VERSION 3.21)

project(modbus_node_tests LANGUAGES C)

set(UNITY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../vendor/Unity")
set(SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src")

add_executable(test_modbus_rtu
    test_modbus_rtu.c
    ${SRC_DIR}/modbus_rtu.c
    ${SRC_DIR}/regs.c
    ${UNITY_DIR}/src/unity.c
)

add_executable(test_bus_devices
    test_bus_devices.c
    ${SRC_DIR}/spi_flash_sim.c
    ${SRC_DIR}/i2c_temp_sim.c
    ${UNITY_DIR}/src/unity.c
)

foreach(tgt test_modbus_rtu test_bus_devices)
    target_include_directories(${tgt} PRIVATE ${SRC_DIR} ${UNITY_DIR}/src)
    target_compile_options(${tgt} PRIVATE -Wall -Wextra -g -O1)
endforeach()

enable_testing()
add_test(NAME modbus_rtu COMMAND test_modbus_rtu)
add_test(NAME bus_devices COMMAND test_bus_devices)
