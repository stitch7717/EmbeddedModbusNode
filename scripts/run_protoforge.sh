#!/usr/bin/env bash
# 启动 ProtoForge 工业协议仿真平台（仅后端 API + 协议服务，浏览器界面用 run 不加参数）
# 首次启动会自动生成管理员密码，保存在 vendor/ProtoForge/data/.admin_password
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PY="$ROOT/.venv/Scripts/python.exe"
[ -x "$PY" ] || PY="python"

echo "ProtoForge 地址：http://127.0.0.1:8000  文档：/docs"
echo "管理员密码：$(cat "$ROOT/vendor/ProtoForge/data/.admin_password" 2>/dev/null || echo 未生成)"
exec "$PY" -m protoforge run --host 127.0.0.1 --port 8000
