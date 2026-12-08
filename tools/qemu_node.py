"""QEMU 生命周期管理：供 pytest 自动拉起/关闭仿真节点。

设计考虑：
  - 串口用 `-serial tcp:127.0.0.1:PORT,server,nowait`，QEMU 变成 TCP server，
    测试脚本直接连上去就是一条「虚拟串口线」，不需要真实 COM 口或硬件；
  - 启动后要等端口真正可连，仅靠 sleep 不可靠，这里做重试探测；
  - 退出时确保进程被杀掉，避免端口占用影响下一轮（连续跑多轮时很关键）。
"""

from __future__ import annotations

import os
import socket
import subprocess
import time
from pathlib import Path

PROJECT_ROOT = Path(__file__).resolve().parent.parent
FIRMWARE_ELF = PROJECT_ROOT / "firmware" / "build" / "modbus_node.elf"
QEMU_CANDIDATES = [
    r"C:\Program Files\qemu\qemu-system-arm.exe",
    "qemu-system-arm",
]


def _qemu_bin() -> str:
    for cand in QEMU_CANDIDATES:
        if os.path.sep in cand:
            if Path(cand).exists():
                return cand
        else:
            return cand
    raise FileNotFoundError("找不到 qemu-system-arm，请确认已安装 QEMU")


class QemuNode:
    def __init__(self, port: int = 5555):
        self.port = port
        self.proc: subprocess.Popen | None = None

    def start(self, timeout: float = 15.0) -> "QemuNode":
        if not FIRMWARE_ELF.exists():
            raise FileNotFoundError(
                f"固件未编译：{FIRMWARE_ELF}\n先执行 scripts/build_firmware.sh"
            )
        cmd = [
            _qemu_bin(),
            "-M", "lm3s6965evb",
            "-kernel", str(FIRMWARE_ELF),
            "-serial", f"tcp:127.0.0.1:{self.port},server,nowait",
            "-monitor", "none",
            "-nographic",
        ]
        self.proc = subprocess.Popen(
            cmd, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )

        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                with socket.create_connection(("127.0.0.1", self.port), timeout=0.5):
                    return self
            except OSError:
                time.sleep(0.2)
        self.stop()
        raise TimeoutError(f"QEMU 串口端口 {self.port} 在 {timeout}s 内未就绪")

    def stop(self) -> None:
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self.proc.kill()
        self.proc = None
