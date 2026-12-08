"""ProtoForge REST 客户端（零依赖，仅标准库 urllib）

用途：把「工业协议仿真平台」当成被测系统/测试环境工装来用 ——
测试脚本通过 REST 建虚拟设备、改点位值、注入故障，再用真实的 Modbus/TCP
客户端去读，验证上位机侧看到的数据是否符合预期。

为什么不直接用 ProtoForge 自带的 CLI：
  自动化测试需要在用例里精确控制设备生命周期和故障时序，CLI 是给人用的，
  REST 才能嵌进 pytest 的 fixture 与断言里。
"""

from __future__ import annotations

import json
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path


class ProtoForgeError(Exception):
    pass


class ProtoForgeClient:
    def __init__(self, base: str = "http://127.0.0.1:8000",
                 username: str = "admin", password: str | None = None,
                 password_file: str | Path | None = None):
        self.base = base.rstrip("/")
        self.token: str | None = None
        self.username = username
        self.password = password or self._read_password(password_file)

    # ---------- 基础 ----------

    @staticmethod
    def _read_password(password_file: str | Path | None) -> str:
        if password_file:
            return Path(password_file).read_text(encoding="utf-8").strip()
        # ProtoForge 首次启动会自动生成管理员密码，保存在 data/.admin_password
        default = Path(__file__).resolve().parent.parent / "vendor" / "ProtoForge" / "data" / ".admin_password"
        if default.exists():
            return default.read_text(encoding="utf-8").strip()
        raise ProtoForgeError("未提供管理员密码，且找不到 data/.admin_password")

    def _request(self, method: str, path: str, body=None, query=None, raw=False):
        url = self.base + path
        if query:
            url += "?" + urllib.parse.urlencode(query)
        data = None
        headers = {"Accept": "application/json"}
        if body is not None:
            data = json.dumps(body).encode("utf-8")
            headers["Content-Type"] = "application/json"
        if self.token:
            headers["Authorization"] = f"Bearer {self.token}"
        req = urllib.request.Request(url, data=data, headers=headers, method=method)
        try:
            with urllib.request.urlopen(req, timeout=20) as resp:
                payload = resp.read().decode("utf-8")
        except urllib.error.HTTPError as exc:
            detail = exc.read().decode("utf-8", "replace")[:300]
            raise ProtoForgeError(f"{method} {path} -> HTTP {exc.code}: {detail}") from exc
        if raw:
            return payload
        return json.loads(payload) if payload else None

    # ---------- 认证 ----------

    def login(self) -> "ProtoForgeClient":
        data = self._request("POST", "/api/v1/auth/login",
                             body={"username": self.username, "password": self.password})
        token = data.get("access_token") or (data.get("data") or {}).get("access_token")
        if not token:
            raise ProtoForgeError(f"登录失败，未返回 token: {str(data)[:200]}")
        self.token = token
        return self

    # ---------- 协议服务 ----------

    def protocols(self) -> list[dict]:
        data = self._request("GET", "/api/v1/protocols")
        return data.get("protocols", data if isinstance(data, list) else [])

    def protocol_status(self, name: str) -> dict | None:
        for p in self.protocols():
            if p.get("name") == name:
                return p
        return None

    def start_protocol(self, name: str) -> None:
        self._request("POST", f"/api/v1/protocols/{name}/start")

    def stop_protocol(self, name: str) -> None:
        self._request("POST", f"/api/v1/protocols/{name}/stop")

    # ---------- 设备 ----------

    def instantiate_template(self, template_id: str, device_id: str, device_name: str) -> dict:
        """按模板生成设备配置（不落库），返回 DeviceConfig。"""
        return self._request("POST", f"/api/v1/templates/{template_id}/instantiate",
                             query={"device_id": device_id, "device_name": device_name})

    def create_device(self, config: dict) -> dict:
        return self._request("POST", "/api/v1/devices", body=config)

    def create_from_template(self, template_id: str, device_id: str, device_name: str) -> dict:
        cfg = self.instantiate_template(template_id, device_id, device_name)
        cfg["id"] = device_id
        cfg["name"] = device_name
        return self.create_device(cfg)

    def list_devices(self) -> list[dict]:
        data = self._request("GET", "/api/v1/devices")
        return data.get("devices", data if isinstance(data, list) else [])

    def start_device(self, device_id: str) -> None:
        self._request("POST", f"/api/v1/devices/{device_id}/start")

    def stop_device(self, device_id: str) -> None:
        self._request("POST", f"/api/v1/devices/{device_id}/stop")

    def delete_device(self, device_id: str) -> None:
        self._request("DELETE", f"/api/v1/devices/{device_id}")

    def device_detail(self, device_id: str) -> dict:
        return self._request("GET", f"/api/v1/devices/{device_id}/detail")

    def points(self, device_id: str) -> list[dict]:
        data = self._request("GET", f"/api/v1/devices/{device_id}/points")
        if isinstance(data, dict):
            return data.get("points", [])
        return data or []

    def point_value(self, device_id: str, point_name: str) -> float | None:
        for p in self.points(device_id):
            if p.get("name") == point_name:
                return p.get("value")
        return None

    def force_point(self, device_id: str, point_name: str, value: float) -> None:
        self._request("POST", f"/api/v1/devices/{device_id}/points/{point_name}/force",
                      body={"value": value})

    def reset_point(self, device_id: str, point_name: str) -> None:
        self._request("POST", f"/api/v1/devices/{device_id}/points/{point_name}/reset")

    # ---------- 故障注入 ----------

    def fault_types(self) -> list[str]:
        data = self._request("GET", "/api/v1/faults/types")
        if isinstance(data, list):
            return [d if isinstance(d, str) else d.get("type") or d.get("name") for d in data]
        return data.get("types", [])

    def inject_fault(self, device_id: str, fault_type: str, target: str | None = None,
                     duration: float | None = None, parameters: dict | None = None,
                     auto_activate: bool = True) -> dict:
        body = {"fault_type": fault_type, "auto_activate": auto_activate}
        if target:
            body["target"] = target
        if duration is not None:
            body["duration"] = duration
        if parameters:
            body["parameters"] = parameters
        return self._request("POST", f"/api/v1/devices/{device_id}/faults", body=body)

    def device_faults(self, device_id: str) -> list[dict]:
        data = self._request("GET", f"/api/v1/devices/{device_id}/faults")
        return data.get("faults", data if isinstance(data, list) else [])

    def clear_faults(self, device_id: str | None = None) -> None:
        body = {"device_id": device_id} if device_id else {}
        self._request("POST", "/api/v1/faults/clear", body=body)
