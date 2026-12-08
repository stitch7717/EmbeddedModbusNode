#!/usr/bin/env bash
# 全量测试：固件编译 → 主机单元测试（Unity）→ QEMU 端到端测试（pytest）
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export PATH="/c/msys64/ucrt64/bin:/c/Program Files/CMake/bin:/c/Users/stitch77/AppData/Local/Microsoft/WinGet/Packages/Kitware.CMake_Microsoft.Winget.Source_8wekyb3d8bbwe/cmake-4.4.4-windows-x86_64/bin:/c/Users/stitch77/AppData/Local/Microsoft/WinGet/Packages/Ninja-build.Ninja_Microsoft.Winget.Source_8wekyb3d8bbwe:$PATH"

PY="$ROOT/.venv/Scripts/python.exe"
[ -x "$PY" ] || PY="python"

echo "===== 1/3 编译固件 ====="
"$ROOT/scripts/build_firmware.sh"

echo
echo "===== 2/3 主机单元测试（Unity，无需硬件） ====="
cmake -S "$ROOT/tests" -B "$ROOT/tests/build" -G Ninja \
      -DCMAKE_MAKE_PROGRAM="$(command -v ninja)" \
      -DCMAKE_C_COMPILER="C:/msys64/ucrt64/bin/gcc.exe" \
      -DCMAKE_BUILD_TYPE=Debug
cmake --build "$ROOT/tests/build"
"$ROOT/tests/build/test_modbus_rtu.exe"
"$ROOT/tests/build/test_bus_devices.exe"

echo
echo "===== 3/3 QEMU 端到端测试（pytest + 虚拟串口） ====="
cd "$ROOT"
"$PY" -m pytest tests/test_modbus_e2e.py -v
