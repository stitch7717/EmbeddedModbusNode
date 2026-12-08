#!/usr/bin/env bash
# ProtoForge 侧验收：先确保平台在跑（scripts/run_protoforge.sh），再跑两套用例
#   - 平台/工装：设备生命周期、故障注入、协议服务启停
#   - MQTT 通道：QoS、通配符路由、保留消息
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PY="$ROOT/.venv/Scripts/python.exe"
[ -x "$PY" ] || PY="python"

cd "$ROOT"
"$PY" -m pytest tests/test_protoforge_platform.py tests/test_protoforge_mqtt.py -v
