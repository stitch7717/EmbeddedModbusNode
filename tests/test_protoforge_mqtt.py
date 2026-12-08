"""MQTT Broker 自动化验收（ProtoForge 内置 amqtt Broker）

测试开发 JD 把 MQTT 与 Modbus 并列写进硬要求，所以这里补一条协议线：
用 paho 客户端做真实的连接/订阅/发布/断言，验证 Broker 的可用性、
QoS 语义与通配符路由是否符合预期。

注意：这是一条**独立于设备仿真的链路测试**——测的是「测试环境里的 MQTT 通道可信不可信」，
就像工业现场要先确认网关的 MQTT 通道通不通，再去测业务逻辑。
"""

from __future__ import annotations

import socket
import sys
import threading
import time
import uuid
from pathlib import Path

import paho.mqtt.client as mqtt
import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))

from protoforge_client import ProtoForgeClient, ProtoForgeError  # noqa: E402

BASE = "http://127.0.0.1:8000"
MQTT_HOST = "127.0.0.1"
MQTT_PORT = 1883


# ---------------- 夹具 ----------------

@pytest.fixture(scope="module")
def broker():
    try:
        pf = ProtoForgeClient(base=BASE).login()
    except Exception as exc:                                  # noqa: BLE001
        pytest.skip(f"ProtoForge 未启动（{exc}），先执行 scripts/run_protoforge.sh")
    pf.start_protocol("mqtt")
    deadline = time.time() + 15
    while time.time() < deadline:
        if _port_open(MQTT_PORT):
            break
        time.sleep(0.3)
    else:
        pytest.fail(f"MQTT Broker 15s 内未监听 {MQTT_PORT}")
    return MQTT_PORT


class Probe:
    """封装 paho 客户端：订阅、发布、等消息，超时即失败。"""

    def __init__(self, client_id: str | None = None):
        self.client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2,
                                  client_id=client_id or f"probe-{uuid.uuid4().hex[:8]}")
        self.messages: list[tuple[str, bytes, int]] = []
        self.connected = threading.Event()
        self.client.on_connect = self._on_connect
        self.client.on_message = self._on_message

    def _on_connect(self, client, userdata, flags, reason_code, properties=None):
        if reason_code == 0:
            self.connected.set()

    def _on_message(self, client, userdata, msg):
        self.messages.append((msg.topic, msg.payload, msg.qos))

    def __enter__(self) -> "Probe":
        self.client.connect(MQTT_HOST, MQTT_PORT, keepalive=15)
        self.client.loop_start()
        assert self.connected.wait(5), "MQTT 连接 5s 内未建立"
        return self

    def __exit__(self, *exc):
        self.client.loop_stop()
        self.client.disconnect()

    def subscribe(self, topic: str, qos: int = 0) -> None:
        rc, _mid = self.client.subscribe(topic, qos=qos)
        assert rc == mqtt.MQTT_ERR_SUCCESS, f"订阅失败 rc={rc}"
        time.sleep(0.2)          # 等 Broker 完成订阅注册

    def publish(self, topic: str, payload: bytes | str, qos: int = 0) -> None:
        if isinstance(payload, str):
            payload = payload.encode()
        info = self.client.publish(topic, payload, qos=qos)
        info.wait_for_publish(timeout=5)
        assert info.rc == mqtt.MQTT_ERR_SUCCESS, f"发布失败 rc={info.rc}"

    def wait_message(self, timeout: float = 5.0) -> tuple[str, bytes, int]:
        deadline = time.time() + timeout
        while time.time() < deadline:
            if self.messages:
                return self.messages.pop(0)
            time.sleep(0.05)
        raise AssertionError(f"{timeout}s 内未收到任何消息")


def _port_open(port: int, timeout: float = 1.0) -> bool:
    try:
        with socket.create_connection((MQTT_HOST, port), timeout=timeout):
            return True
    except OSError:
        return False


# ---------------- 用例 ----------------

def test_broker_port_listening(broker):
    assert _port_open(broker), f"MQTT 端口 {broker} 不可连"


def test_publish_subscribe_qos0(broker):
    """QoS0 往返：订阅方必须收到与发布完全一致的 payload。"""
    topic = f"pytest/mqtt/{uuid.uuid4().hex[:6]}"
    with Probe() as probe:
        probe.subscribe(topic)
        probe.publish(topic, "hello-forge", qos=0)
        got_topic, payload, _qos = probe.wait_message()
    assert got_topic == topic
    assert payload == b"hello-forge"


def test_publish_subscribe_qos1(broker):
    """QoS1 往返：至少一次投递，payload 与主题都必须正确。"""
    topic = f"pytest/mqtt/qos1/{uuid.uuid4().hex[:6]}"
    with Probe() as probe:
        probe.subscribe(topic, qos=1)
        probe.publish(topic, b'{"temp":23.5,"seq":1}', qos=1)
        got_topic, payload, qos = probe.wait_message()
    assert got_topic == topic
    assert payload == b'{"temp":23.5,"seq":1}'
    assert qos == 1


def test_wildcard_subscription_routes(broker):
    """通配符路由：订阅 line/+/status 应收到 line/A/status，但收不到 line/A/data。"""
    prefix = f"pytest/line/{uuid.uuid4().hex[:6]}"
    with Probe() as probe:
        probe.subscribe(f"{prefix}/+/status", qos=1)
        probe.publish(f"{prefix}/A/status", "running", qos=1)
        probe.publish(f"{prefix}/A/data", "should-not-arrive", qos=1)

        got_topic, payload, _ = probe.wait_message(timeout=5)
        assert got_topic == f"{prefix}/A/status", f"收到错误主题: {got_topic}"
        assert payload == b"running"

        # 再等 1 秒确认没有多余消息被投递过来
        time.sleep(1.0)
        assert not probe.messages, f"通配符误投递: {probe.messages}"


def test_multiple_subscribers_each_receive(broker):
    """一对多分发：两个订阅者都应收到同一条消息（现场多个上位机同时订阅的场景）。"""
    topic = f"pytest/mqtt/fanout/{uuid.uuid4().hex[:6]}"
    with Probe() as a, Probe() as b:
        a.subscribe(topic, qos=1)
        b.subscribe(topic, qos=1)
        a.publish(topic, "broadcast", qos=1)

        assert a.wait_message()[1] == b"broadcast"
        assert b.wait_message()[1] == b"broadcast"


def test_retained_message_delivered_on_late_subscribe(broker):
    """保留消息：先发布 retained，后订阅的客户端也必须立刻收到（配置下发场景常用）。"""
    topic = f"pytest/mqtt/retained/{uuid.uuid4().hex[:6]}"
    with Probe() as publisher:
        publisher.publish(topic, "config-v1", qos=1)
        # 用 retain 标记再发一次，覆盖前面的普通消息
        publisher.client.publish(topic, "config-retained", qos=1, retain=True).wait_for_publish(5)

    time.sleep(0.3)
    with Probe() as late:
        late.subscribe(topic, qos=1)
        _topic, payload, _ = late.wait_message(timeout=5)
        assert payload == b"config-retained", f"保留消息未下发: {payload}"
