"""pytest 夹具：整个会话只启动一次 QEMU，所有用例复用同一条串口连接。

为什么不再「每个用例新建连接」（踩过的坑）：
  QEMU 的 `-serial tcp:...,server,nowait` 在客户端断开后并不会可靠地把新连接
  重新绑定到串口 chardev——表现是前面的用例全过，某个用例断开重连之后，后面所有
  请求都收不到响应（TCP 连得上，但没有数据回流）。
  真实串口本来也只有一条线，所以这里改成会话级单连接，并在每个用例前排空残留
  字节，语义更接近物理串口，也消除了这类随机失败。
"""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))

from qemu_node import QemuNode          # noqa: E402
from rtu_client import RtuTcpClient     # noqa: E402

PORT = 5555


@pytest.fixture(scope="session")
def qemu():
    node = QemuNode(port=PORT).start()
    yield node
    node.stop()


@pytest.fixture(scope="session")
def serial(qemu):
    """会话级串口连接：一条虚拟串口线贯穿所有用例。"""
    c = RtuTcpClient(port=PORT, slave=1, timeout=2.0)
    yield c
    c.close()


@pytest.fixture
def client(serial):
    """每个用例前把上一轮残留的字节读干净，避免偶发串帧。"""
    serial.drain()
    return serial
