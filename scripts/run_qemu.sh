#!/usr/bin/env bash
# 在 QEMU 里跑固件，并把串口暴露成 TCP 端口（默认 5555）
# 用法：scripts/run_qemu.sh [端口]
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PORT="${1:-5555}"
ELF="$ROOT/firmware/build/modbus_node.elf"
QEMU="/c/Program Files/qemu/qemu-system-arm.exe"

[ -f "$ELF" ] || { echo "固件不存在，先执行 scripts/build_firmware.sh"; exit 1; }

echo "启动 QEMU：lm3s6965evb，串口映射到 tcp://127.0.0.1:$PORT"
exec "$QEMU" -M lm3s6965evb -kernel "$ELF" \
     -serial "tcp:127.0.0.1:$PORT,server,nowait" \
     -monitor none -nographic
