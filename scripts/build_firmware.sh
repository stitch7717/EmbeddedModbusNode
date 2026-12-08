#!/usr/bin/env bash
# 编译固件（arm-none-eabi + CMake + Ninja）
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

# 交叉编译器来自 MSYS2 ucrt64；CMake / Ninja 来自 winget（装在用户目录下）
export PATH="/c/msys64/ucrt64/bin:/c/Program Files/CMake/bin:/c/Users/stitch77/AppData/Local/Microsoft/WinGet/Packages/Kitware.CMake_Microsoft.Winget.Source_8wekyb3d8bbwe/cmake-4.4.4-windows-x86_64/bin:/c/Users/stitch77/AppData/Local/Microsoft/WinGet/Packages/Ninja-build.Ninja_Microsoft.Winget.Source_8wekyb3d8bbwe:$PATH"

NINJA_BIN="$(command -v ninja)"
BUILD_DIR="${BUILD_DIR:-$ROOT/firmware/build}"

cmake -S "$ROOT/firmware" -B "$BUILD_DIR" -G Ninja \
      -DCMAKE_MAKE_PROGRAM="$NINJA_BIN" \
      -DCMAKE_TOOLCHAIN_FILE="$ROOT/firmware/cmake/arm-none-eabi.cmake" \
      -DCMAKE_BUILD_TYPE=Debug \
      ${APP_DEBUG_LOG:+-DAPP_DEBUG_LOG=ON}

cmake --build "$BUILD_DIR"

echo "固件产物：$BUILD_DIR/modbus_node.elf"
