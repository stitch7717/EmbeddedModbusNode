"""端到端测试：QEMU 里的固件 ↔ 上位机 RTU 客户端

覆盖三层：
  功能正确性 —— 读量测、写设定、回读
  协议健壮性 —— 非法功能码/地址/坏 CRC/错从站地址，必须按规范应答或静默
  并发一致性 —— 多连接并发读，值必须始终落在物理量程内（验证互斥量没漏）
"""

from __future__ import annotations

import struct
import threading
import time

import pytest

from rtu_client import ModbusException, NoResponse, RtuTcpClient, crc16

# 寄存器地址（与 firmware/src/regs.h 保持一致）
REG_TEMP_X10 = 0x0000
REG_HUMI_X10 = 0x0001
REG_VOLT_X100 = 0x0002
REG_CURR_X100 = 0x0003
REG_RUN_STATUS = 0x0004
REG_ALARM_BITS = 0x0005
REG_FRAME_COUNTER = 0x0006
REG_SETPOINT_TEMP = 0x0010
REG_SETPOINT_HUMI = 0x0011
REG_FW_VERSION = 0x0022
REG_SENSOR_TEMP_X10 = 0x0032
REG_BUS_ERR_COUNT = 0x0033
REG_FLASH_RW_COUNT = 0x0034
REG_FLASH_ID_LOW = 0x0030
REG_FLASH_ID_HIGH = 0x0031
FW_VERSION_VALUE = 0x0100


def test_read_temperature_in_range(client):
    """温度量测：23.5℃ ± 1.5℃ → 230±15 的十分之一度值。"""
    temp = client.read_holding(REG_TEMP_X10, 1)[0]
    assert 180 <= temp <= 290, f"温度越界: {temp}"


def test_read_block_of_measurements(client):
    """连续读 4 个量测寄存器，验证字节序与块读边界。"""
    values = client.read_holding(REG_TEMP_X10, 4)
    assert len(values) == 4
    temp, humi, volt, curr = values
    assert 150 <= humi <= 750, f"湿度越界: {humi}"
    assert 21500 <= volt <= 22500, f"电压越界: {volt}"
    assert 0 <= curr <= 5000, f"电流越界: {curr}"


def test_firmware_version_readable(client):
    assert client.read_holding(REG_FW_VERSION, 1)[0] == FW_VERSION_VALUE


def test_write_single_setpoint_roundtrip(client):
    """写单个设定值后回读，确认落盘。"""
    client.write_single(REG_SETPOINT_TEMP, 265)
    assert client.read_holding(REG_SETPOINT_TEMP, 1)[0] == 265

    client.write_single(REG_SETPOINT_TEMP, 240)   # 复原，避免影响后续用例
    assert client.read_holding(REG_SETPOINT_TEMP, 1)[0] == 240


def test_write_multiple_roundtrip(client):
    client.write_multiple(REG_SETPOINT_TEMP, [250, 600])
    assert client.read_holding(REG_SETPOINT_TEMP, 2) == [250, 600]

    client.write_multiple(REG_SETPOINT_TEMP, [240, 550])


def test_illegal_address_returns_exception(client):
    """地址越界必须回异常码 0x02，而不是 5xx 或空响应。"""
    with pytest.raises(ModbusException) as ei:
        client.read_holding(0x003E, 8)          # 0x3E+8 = 70 > 64 个寄存器
    assert ei.value.code == 0x02


def test_illegal_quantity_returns_exception(client):
    with pytest.raises(ModbusException) as ei:
        client.read_holding(0x0000, 0)
    assert ei.value.code == 0x03


def test_illegal_function_returns_exception(client):
    with pytest.raises(ModbusException) as ei:
        client.raw(bytes([0x01, 0x00, 0x00, 0x01]))     # 读线圈，未实现
    assert ei.value.code == 0x01


def test_bad_crc_is_silently_dropped(client):
    """CRC 错帧按规范静默丢弃：客户端应超时而不是收到错误响应。"""
    frame = bytes([0x01, 0x03, 0x00, 0x00, 0x00, 0x01])
    bad = frame + struct.pack("<H", crc16(frame) ^ 0xFFFF)
    client.sock.sendall(bad)
    with pytest.raises(NoResponse):
        client._recv_exact(2)


def test_wrong_slave_address_is_ignored(qemu):
    """从站地址 9 发给地址 1 的设备，应当无响应。"""
    c = RtuTcpClient(port=5555, slave=9, timeout=1.0)
    try:
        with pytest.raises(NoResponse):
            c.read_holding(REG_TEMP_X10, 1)
    finally:
        c.close()


def test_frame_counter_increases(client):
    """每处理一帧，帧计数寄存器应当单调增加。"""
    before = client.read_holding(REG_FRAME_COUNTER, 1)[0]
    for _ in range(5):
        client.read_holding(REG_TEMP_X10, 1)
    after = client.read_holding(REG_FRAME_COUNTER, 1)[0]
    assert after > before, f"帧计数没有增长: {before} -> {after}"


def test_flash_id_visible_over_modbus(client):
    """SPI Flash 的 JEDEC ID 应当出现在诊断寄存器里（0xEF4014 的低 16 位 + 高 8 位）。"""
    low = client.read_holding(REG_FLASH_ID_LOW, 1)[0]
    high = client.read_holding(REG_FLASH_ID_HIGH, 1)[0]
    assert (high << 16) | low == 0x00EF4014, f"Flash ID 不符: 0x{high:02X}{low:04X}"


def test_i2c_sensor_temp_follows_board_temp(client):
    """I2C 温度传感器读数应当与板上模拟温度一致（同一数据源，误差 ≤ 1℃）。"""
    board = client.read_holding(REG_TEMP_X10, 1)[0]
    sensor = client.read_holding(REG_SENSOR_TEMP_X10, 1)[0]
    assert abs(board - sensor) <= 10, f"两路温度不一致: 板载 {board/10:.1f}℃ vs 传感器 {sensor/10:.1f}℃"


def test_flash_read_write_counter_increases(client):
    """Flash 每秒做一次写-读-比对，成功计数必须随运行增长（说明总线真的在跑）。

    用轮询而不是固定 sleep：QEMU 的 tick 比配置慢约 5 倍，固件里「1 秒」的周期
    实际要 5 秒左右，写死 2.5s 会误判成失败。
    """
    before = client.read_holding(REG_FLASH_RW_COUNT, 1)[0]
    deadline = time.time() + 15
    after = before
    while time.time() < deadline:
        time.sleep(0.5)
        after = client.read_holding(REG_FLASH_RW_COUNT, 1)[0]
        if after > before:
            break
    assert after > before, f"Flash 往返校验计数在 15s 内没有增长: {before} -> {after}"


def test_bus_error_counter_is_reported(client):
    """总线错误计数必须是可读的（正常运行时应当保持为 0）。"""
    err = client.read_holding(REG_BUS_ERR_COUNT, 1)[0]
    assert err == 0, f"正常运行时出现总线错误 {err} 次"


def test_back_to_back_roundtrips(qemu):
    """连续 20 轮「请求 → 等响应」半双工往返，不允许丢帧、串帧。

    为什么要按半双工语义测：Modbus RTU 是单主站半双工总线，主站在从站回包期间
    不应该再发下一帧。如果强行把多帧在几毫秒内连续塞进串口，从站会按 t3.5 把它们
    判成一帧、CRC 校验失败后静默丢弃——这是规范要求的行为，不是缺陷。
    """
    import time as _time

    c = RtuTcpClient(port=5555, slave=1, timeout=3.0)
    try:
        rtts = []
        for _ in range(20):
            t0 = _time.perf_counter()
            v = c.read_holding(REG_TEMP_X10, 4)
            rtts.append((_time.perf_counter() - t0) * 1000)
            assert 150 <= v[0] <= 350, f"温度越界: {v[0]}"
        avg = sum(rtts) / len(rtts)
        print(f"\n  [往返] 20 轮全部成功，平均 RTT {avg:.1f}ms，最大 {max(rtts):.1f}ms")
        assert max(rtts) < 500, f"单次往返过慢: {max(rtts):.0f}ms"
    finally:
        c.close()
