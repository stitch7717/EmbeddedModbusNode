#!/usr/bin/env bash
# 拉取第三方依赖到 vendor/（不随仓库分发，避免仓库体积过大）
#
# 注意：git 走系统代理时容易 502，这里统一直连；
# 若你的网络必须走代理，删掉下面的 env -u 前缀即可。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
# 协议栈库（submodule）先初始化，否则固件编译会找不到头文件
if [ -d .git ]; then
    echo "初始化子模块 lib/modbus_core ..."
    env -u http_proxy -u https_proxy -u HTTP_PROXY -u HTTPS_PROXY \
        git submodule update --init --recursive || echo "子模块初始化失败，请手动执行 git submodule update --init"
fi

mkdir -p vendor

clone() {
    local url="$1" dir="$2"
    if [ -d "vendor/$dir/.git" ]; then
        echo "已存在，跳过: vendor/$dir"
        return
    fi
    echo "拉取 $url -> vendor/$dir"
    env -u http_proxy -u https_proxy -u HTTP_PROXY -u HTTPS_PROXY \
        git clone --depth 1 "$url" "vendor/$dir"
}

# 必需：FreeRTOS 内核（固件用）、Unity（单元测试用）
clone https://github.com/FreeRTOS/FreeRTOS-Kernel.git FreeRTOS-Kernel
clone https://github.com/ThrowTheSwitch/Unity.git Unity

# 可选：工业协议仿真平台（跑 tests/test_protoforge_*.py 需要）
clone https://github.com/suoten/ProtoForge.git ProtoForge

echo
echo "完成。接下来："
echo "  bash scripts/build_firmware.sh     # 编译固件"
echo "  bash scripts/test_all.sh           # 固件侧全量测试"
echo "  pip install -e vendor/ProtoForge && bash scripts/test_protoforge.sh   # 平台侧测试"
