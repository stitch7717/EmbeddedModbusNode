"""pytest 夹具：整个会话只启动一次 QEMU，每个用例用独立连接。"""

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


@pytest.fixture
def client(qemu):
    c = RtuTcpClient(port=PORT, slave=1, timeout=2.0)
    yield c
    c.close()
