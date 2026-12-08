"""Modbus RTU over TCP 客户端（零依赖，仅标准库）

为什么要自己写而不是直接用 pymodbus：
  1. 被测固件跑在 QEMU 里，串口用 QEMU 的 tcp server 暴露成一个 socket，
     pymodbus 的串口客户端需要 rtu-over-tcp 的 framing 支持，版本间差异较大；
  2. 教学/面试角度，自己实现 CRC 与帧拼装能讲清楚每一字节的含义；
  3. pymodbus 仍然保留在 vendor/ 下，作为对照实现（见 tests/test_pymodbus_compare.py）。

帧格式：地址(1) + 功能码(1) + 数据(N) + CRC(2，低字节在前)
"""

from __future__ import annotations

import socket
import struct


def crc16(data: bytes) -> int:
    """标准 Modbus CRC16（多项式 0xA001，初值 0xFFFF）。"""
    crc = 0xFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            if crc & 0x0001:
                crc = (crc >> 1) ^ 0xA001
            else:
                crc >>= 1
    return crc


class ModbusException(Exception):
    """从站返回的异常响应。"""

    CODES = {
        0x01: "非法功能码",
        0x02: "非法数据地址",
        0x03: "非法数据值",
        0x04: "从站设备故障",
    }

    def __init__(self, code: int):
        self.code = code
        super().__init__(f"Modbus 异常 0x{code:02X}: {self.CODES.get(code, '未知')}")


class NoResponse(Exception):
    """超时未收到响应（帧被静默丢弃时会这样）。"""


class RtuTcpClient:
    def __init__(self, host: str = "127.0.0.1", port: int = 5555,
                 slave: int = 1, timeout: float = 2.0):
        self.slave = slave
        self.timeout = timeout
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.settimeout(timeout)

    def close(self) -> None:
        try:
            self.sock.close()
        except OSError:
            pass

    # ---------- 底层收发 ----------

    def _exchange(self, pdu: bytes) -> bytes:
        frame = bytes([self.slave]) + pdu
        frame += struct.pack("<H", crc16(frame))
        self.sock.sendall(frame)

        # 按「静默间隔」收整帧，而不是按功能码猜长度：
        # QEMU 的 TCP 串口会把一帧拆成多个 TCP 段，按结构一次读容易读到半帧，
        # 真实串口也是靠 3.5 字符静默判帧，这里用空闲间隔作为帧结束标志。
        #
        # 空闲窗口取 250ms 而不是 50ms：QEMU 不是实时系统，实测 tick 周期在
        # 5~15ms 之间随宿主机负载浮动，从站按 t3.5 判帧后回包可能晚于 60ms，
        # 窗口太小会把「慢」误判成「没响应」。
        full = self._read_until_idle()

        if len(full) < 4:
            raise ValueError(f"响应过短: {full.hex()}")
        fc = full[1]
        if fc & 0x80:
            self._check_crc(full)
            if len(full) >= 3:
                raise ModbusException(full[2])
        self._check_crc(full)
        return full

    def drain(self, idle: float = 0.05) -> bytes:
        """丢弃接收缓冲里的残留字节（用例之间做隔离）。"""
        try:
            return self._read_until_idle(idle=idle) or b""
        except NoResponse:
            return b""

    def _read_until_idle(self, idle: float = 0.25, max_len: int = 300) -> bytes:
        buf = b""
        prev_timeout = self.sock.gettimeout()
        self.sock.settimeout(idle)
        try:
            while len(buf) < max_len:
                try:
                    chunk = self.sock.recv(256)
                except socket.timeout:
                    if buf:
                        break
                    raise NoResponse("等待响应超时")
                if not chunk:
                    break
                buf += chunk
        finally:
            self.sock.settimeout(prev_timeout)
        return buf

    def _recv_exact(self, n: int) -> bytes:
        buf = b""
        while len(buf) < n:
            try:
                chunk = self.sock.recv(n - len(buf))
            except socket.timeout as exc:
                raise NoResponse("等待响应超时") from exc
            if not chunk:
                raise NoResponse("连接被关闭")
            buf += chunk
        return buf

    @staticmethod
    def _check_crc(frame: bytes) -> None:
        if len(frame) < 4:
            raise ValueError(f"响应过短: {frame.hex()}")
        body, crc = frame[:-2], struct.unpack("<H", frame[-2:])[0]
        if crc16(body) != crc:
            raise ValueError(f"响应 CRC 不符: {frame.hex()}")

    # ---------- 业务封装 ----------

    def read_holding(self, start: int, qty: int) -> list[int]:
        resp = self._exchange(bytes([0x03]) + struct.pack(">HH", start, qty))
        byte_count = resp[2]
        if byte_count != qty * 2:
            raise ValueError(f"字节数不符: 期望 {qty * 2}, 实际 {byte_count}")
        data = resp[3:3 + byte_count]
        return list(struct.unpack(f">{qty}H", data))

    def write_single(self, addr: int, value: int) -> None:
        self._exchange(bytes([0x06]) + struct.pack(">HH", addr, value))

    def write_multiple(self, start: int, values: list[int]) -> None:
        pdu = bytes([0x10]) + struct.pack(">HH", start, len(values))
        pdu += bytes([len(values) * 2])
        pdu += struct.pack(f">{len(values)}H", *values)
        self._exchange(pdu)

    def raw(self, pdu: bytes) -> bytes:
        """直接发一帧原始 PDU，用于异常/坏帧测试。"""
        return self._exchange(pdu)
