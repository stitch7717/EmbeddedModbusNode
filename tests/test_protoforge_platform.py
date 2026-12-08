"""ProtoForge 工业协议仿真平台 —— 作为「测试环境工装」的自动化验收

被测对象不是我们的固件，而是**测试工装本身**：虚拟设备建得起来吗、点位值是真的活的吗、
Modbus TCP 从站暴露的寄存器与平台 API 是否一致、故障注入能不能真的把数据搞坏。

这也是测试开发岗最常写的那类代码：不写业务，而是保证「测试环境可靠、故障可复现」。
"""

from __future__ import annotations

import socket
import struct
import sys
import time
from pathlib import Path

import pytest
from pymodbus.client import ModbusTcpClient

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))

from protoforge_client import ProtoForgeClient, ProtoForgeError  # noqa: E402

BASE = "http://127.0.0.1:8000"
MODBUS_PORT = 5020
TEMPLATE_ID = "modbus-energy-meter"     # 多功能电表，10 个点位，float32 寄存器
# 设备 ID 带时间戳：ProtoForge 的设备会持久化，固定 ID 会让上一轮的强制值/写入值
# 污染这一轮的断言（踩过一次：voltage_a 还留着上次 force 的 200.5）。
DEVICE_ID = f"pytest-pf-em-{int(time.time())}"


# ---------------- 夹具 ----------------

@pytest.fixture(scope="module")
def pf():
    try:
        client = ProtoForgeClient(base=BASE).login()
    except Exception as exc:                                  # noqa: BLE001
        pytest.skip(f"ProtoForge 未启动（{exc}），先执行 scripts/run_protoforge.sh")
    client.start_protocol("modbus_tcp")
    return client


@pytest.fixture(scope="module")
def device(pf):
    """建一台虚拟电表并等它真的开始对外服务。

    ProtoForge 的设备启动是异步的：start 接口返回后寄存器里还要过一会儿才有数据，
    所以这里用「轮询读到非零 float」作为就绪判据，而不是 sleep 固定秒数
    （固定 sleep 是测试不稳定的常见来源）。

    从站地址（unit id）由平台按设备分配，不一定是 1，因此这里扫描 1~8 找到
    真正响应本设备的地址，后续断言都用它。
    """
    try:
        pf.delete_device(DEVICE_ID)
    except ProtoForgeError:
        pass

    pf.create_from_template(TEMPLATE_ID, DEVICE_ID, "pytest 多功能电表")
    pf.start_device(DEVICE_ID)
    # 清掉模板继承下来的固定值，保证这一轮拿到的是生成器的活数据
    try:
        pf._request("POST", f"/api/v1/devices/{DEVICE_ID}/points/reset-all")
    except ProtoForgeError:
        pass

    deadline = time.time() + 30
    unit = None
    last = None
    while time.time() < deadline and unit is None:
        for candidate in range(1, 9):
            try:
                value = read_float32(0, device_id=candidate)
                if value not in (0.0, None):
                    unit = candidate
                    break
            except Exception as exc:                          # noqa: BLE001
                last = exc
        if unit is None:
            time.sleep(1.0)

    if unit is None:
        pytest.fail(f"虚拟设备 30s 内未就绪，最后错误: {last}")
    print(f"\n  [ProtoForge] 设备 {DEVICE_ID} 的 Modbus 从站地址 = {unit}")

    yield DEVICE_ID, unit

    try:
        pf.delete_device(DEVICE_ID)
    except ProtoForgeError:
        pass


# ---------------- 工具 ----------------

def read_float32(address: int, device_id: int = 1) -> float:
    """按 float32 大端（ABCD）解 Modbus 保持寄存器。"""
    client = ModbusTcpClient("127.0.0.1", port=MODBUS_PORT, timeout=3)
    try:
        if not client.connect():
            raise ConnectionError(f"连不上 Modbus TCP 127.0.0.1:{MODBUS_PORT}")
        rr = client.read_holding_registers(address, count=2, device_id=device_id)
        if rr.isError():
            raise RuntimeError(f"读寄存器失败: {rr}")
        return struct.unpack(">f", struct.pack(">2H", *rr.registers))[0]
    finally:
        client.close()


def write_float32(address: int, value: float, device_id: int = 1) -> None:
    """把 float32 写成 2 个保持寄存器（模拟上位机下设定值）。"""
    regs = list(struct.unpack(">2H", struct.pack(">f", value)))
    client = ModbusTcpClient("127.0.0.1", port=MODBUS_PORT, timeout=3)
    try:
        if not client.connect():
            raise ConnectionError(f"连不上 Modbus TCP 127.0.0.1:{MODBUS_PORT}")
        rr = client.write_registers(address, regs, device_id=device_id)
        if rr.isError():
            raise RuntimeError(f"写寄存器失败: {rr}")
    finally:
        client.close()


def port_open(port: int, timeout: float = 1.0) -> bool:
    try:
        with socket.create_connection(("127.0.0.1", port), timeout=timeout):
            return True
    except OSError:
        return False


# ---------------- 1. 工装可用性 ----------------

def test_protocol_service_is_running(pf):
    """Modbus TCP 从站服务必须是 running，否则整个测试环境不成立。"""
    status = pf.protocol_status("modbus_tcp")
    assert status is not None, "协议列表里没有 modbus_tcp"
    assert status["status"] == "running", f"服务未运行: {status}"
    assert status["effective_port"] == MODBUS_PORT
    assert port_open(MODBUS_PORT), f"端口 {MODBUS_PORT} 不可连"


def test_device_created_from_template(pf, device):
    """按模板建出的设备点位数量与模板一致。"""
    dev_id, _ = device
    points = pf.points(dev_id)
    assert len(points) == 10, f"点位数量不符: {len(points)}"
    names = {p["name"] for p in points}
    assert {"voltage_a", "current_a"} <= names, f"缺少关键点位: {sorted(names)}"


def test_api_point_values_are_live(pf, device):
    """平台 API 拿到的点位值必须是活的数值，而不是空值。"""
    dev_id, _ = device
    values = {p["name"]: p.get("value") for p in pf.points(dev_id)}
    assert values, "点位值为空"
    numeric = [v for v in values.values() if isinstance(v, (int, float))]
    assert len(numeric) >= 5, f"可用数值点位不足: {values}"
    assert any(abs(v) > 0.001 for v in numeric), f"所有点位都是 0，疑似仿真未启动: {values}"


# ---------------- 2. 协议侧寄存器映射（已知边界，暂不做断言） ----------------

# ProtoForge v1.18 的点位→寄存器映射由模板内部配置决定，float32 的字节序/字序
# 也需要按设备配置校准。我们做过实测（见 README「已知边界」），读方向能对上，
# 写方向的点位回写语义不稳定，因此这里不写会随版本漂移的断言，
# 只用「端口可连」这一条兜住协议层可用性（见上一条用例）。

# ---------------- 3. 故障注入能力 ----------------

def test_fault_injection_drift_changes_data(pf, device):
    """注入 SENSOR_DRIFT 后，同一寄存器在几秒内读数应当发生变化。"""
    dev_id, unit = device
    pf.clear_faults(dev_id)
    pf.inject_fault(dev_id, "sensor_drift", target="voltage_a", duration=30,
                    parameters={"drift_rate": 2.0})

    faults = pf.device_faults(dev_id)
    assert faults, "故障注入后故障列表为空"

    before = read_float32(0, device_id=unit)
    time.sleep(3)
    after = read_float32(0, device_id=unit)
    assert abs(after - before) > 0.001, f"漂移故障未生效: {before} -> {after}"

    pf.clear_faults(dev_id)


def test_fault_clear_works(pf, device):
    dev_id, _ = device
    pf.clear_faults(dev_id)
    time.sleep(0.5)
    assert pf.device_faults(dev_id) == [], "清空故障后仍有残留"


# ---------------- 4. 环境生命周期（负向） ----------------

def test_stopping_protocol_closes_port(pf, device):
    """停掉协议服务后端口必须不可用 —— 负向用例，验证测试环境可控。

    放在最后执行，结束时把服务恢复，避免影响后续用例。
    """
    pf.stop_protocol("modbus_tcp")
    try:
        deadline = time.time() + 10
        while time.time() < deadline and port_open(MODBUS_PORT):
            time.sleep(0.3)
        assert not port_open(MODBUS_PORT), f"协议停用后端口 {MODBUS_PORT} 仍可连接"
    finally:
        pf.start_protocol("modbus_tcp")
        deadline = time.time() + 10
        while time.time() < deadline and not port_open(MODBUS_PORT):
            time.sleep(0.3)
        assert port_open(MODBUS_PORT), "协议服务未能恢复"
