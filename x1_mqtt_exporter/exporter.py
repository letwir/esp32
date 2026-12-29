"""Bounded Meshtastic Protobuf MQTT exporter; no MQTT JSON dependency.

AES-CTR is unauthenticated: valid protobuf is NOT proof of authenticity. Never
use these measurements for authorization. Broker authentication/ACLs and Tailnet
isolation are required; use a private channel key, not the public default key.
"""
from __future__ import annotations

import base64
import binascii
from dataclasses import dataclass, field
import logging
import math
import os
from pathlib import Path
import re
import signal
import struct
import threading
import time
from typing import Mapping

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from google.protobuf.message import DecodeError, Message
from meshtastic.protobuf import mesh_pb2, mqtt_pb2, portnums_pb2, telemetry_pb2
import paho.mqtt.client as mqtt
from prometheus_client import CollectorRegistry, Counter, Gauge, start_http_server
from prometheus_client.core import CounterMetricFamily, GaugeMetricFamily

MAX_MQTT_PAYLOAD_BYTES = 4096
MAX_TRACKED_NODES = 64
DEFAULT_CHANNEL_KEY = bytes.fromhex("d4f1bb3a20290759f0bcffabcf4e6901")
POSITION_PORT = portnums_pb2.POSITION_APP
NODEINFO_PORT = portnums_pb2.NODEINFO_APP
TELEMETRY_PORT = portnums_pb2.TELEMETRY_APP
SUPPORTED_PORTS = {POSITION_PORT, NODEINFO_PORT, TELEMETRY_PORT}
KNOWN_PORTS = frozenset(portnums_pb2.PortNum.values())
ERROR_REASONS = (
    "oversized", "envelope", "packet", "encrypted", "data", "payload",
    "invalid_portnum", "nonfinite", "position", "node_not_allowed", "node_limit",
)
LABELS = ("node_id", "ingest_path", "gateway_id")
LOG = logging.getLogger(__name__)


class PacketError(ValueError):
    def __init__(self, reason: str):
        if reason not in ERROR_REASONS:
            raise ValueError("Unknown error reason")
        self.reason = reason
        super().__init__(reason)


def parse_psk(value: str) -> bytes:
    """Strict base64: only Meshtastic index 1 or a complete AES-128/256 key."""
    try:
        key = base64.b64decode(value, validate=True)
    except (ValueError, binascii.Error, TypeError):
        raise ValueError("MESHTASTIC_PSK must be strict base64 (index 1 or 16/32 bytes)") from None
    if key == b"\x01":
        return DEFAULT_CHANNEL_KEY
    if len(key) not in (16, 32):
        raise ValueError("MESHTASTIC_PSK must decode to index 1 or exactly 16/32 bytes")
    return key


def parse_node_ids(value: str) -> frozenset[int] | None:
    if not value.strip():
        return None
    parts = value.split(",")
    if any(not re.fullmatch(r"!?[0-9a-fA-F]{8}", part.strip()) for part in parts):
        raise ValueError("ALLOWED_NODE_IDS requires comma-separated !xxxxxxxx hex IDs")
    result = frozenset(int(part.strip().lstrip("!"), 16) for part in parts)
    if len(result) > MAX_TRACKED_NODES or 0 in result:
        raise ValueError("ALLOWED_NODE_IDS must contain 1..64 nonzero IDs")
    return result


def port_label(portnum: int) -> str:
    # Unknown protobuf enum integers must not create arbitrary label values.
    return str(portnum) if portnum in KNOWN_PORTS else "other"


def numeric_fields(message: Message, prefix: str = "") -> dict[str, float]:
    """Schema-defined numeric leaves only; optional absence is not zero.

    Proto3 non-presence scalars (notably LocalStats) necessarily expose defaults.
    Strings, bytes, and repeated/map fields never become metrics or labels.
    """
    result = {}
    for descriptor in message.DESCRIPTOR.fields:
        if descriptor.is_repeated:
            continue
        if descriptor.has_presence and not message.HasField(descriptor.name):
            continue
        value = getattr(message, descriptor.name)
        name = prefix + descriptor.name.lower()
        if descriptor.message_type:
            result.update(numeric_fields(value, name + "_"))
        elif descriptor.type not in (descriptor.TYPE_STRING, descriptor.TYPE_BYTES):
            number = float(value)
            if not math.isfinite(number):
                raise PacketError("nonfinite")
            result[name] = number
    return result


def schema_names(message: Message, prefix: str = "") -> set[str]:
    """Finite metric-name inventory from installed/pinned protobuf descriptors."""
    result = set()
    for descriptor in message.DESCRIPTOR.fields:
        if descriptor.is_repeated:
            continue
        name = prefix + descriptor.name.lower()
        if descriptor.message_type:
            result.update(schema_names(getattr(message, descriptor.name), name + "_"))
        elif descriptor.type not in (descriptor.TYPE_STRING, descriptor.TYPE_BYTES):
            result.add(name)
    return result


def position_values(position: mesh_pb2.Position) -> dict[str, float]:
    values = numeric_fields(position, "position_")
    if position.HasField("latitude_i"):
        if not -900000000 <= position.latitude_i <= 900000000:
            raise PacketError("position")
        values["position_latitude_degrees"] = values.pop("position_latitude_i") / 1e7
    if position.HasField("longitude_i"):
        if not -1800000000 <= position.longitude_i <= 1800000000:
            raise PacketError("position")
        values["position_longitude_degrees"] = values.pop("position_longitude_i") / 1e7
    return values


@dataclass(frozen=True)
class DecodedPacket:
    node: int
    packet_id: int
    portnum: int
    values: Mapping[str, float]
    supported: bool


def decode_envelope(payload: bytes, key: bytes, export_position: bool = True) -> DecodedPacket:
    """Pure bytes -> validated event; no network, clock, logging, or shared state."""
    if len(payload) > MAX_MQTT_PAYLOAD_BYTES:
        raise PacketError("oversized")
    if len(key) not in (16, 32):
        raise ValueError("AES key must be exactly 16 or 32 bytes")
    envelope = mqtt_pb2.ServiceEnvelope()
    try:
        envelope.ParseFromString(payload)
    except DecodeError:
        raise PacketError("envelope") from None
    if not envelope.HasField("packet"):
        raise PacketError("packet")
    packet = envelope.packet
    node = getattr(packet, "from")
    if not node or packet.pki_encrypted:
        raise PacketError("packet")
    variant = packet.WhichOneof("payload_variant")
    if variant == "decoded":
        data = packet.decoded
    elif variant == "encrypted":
        if not packet.encrypted:
            raise PacketError("encrypted")
        nonce = struct.pack("<QII", packet.id, node, 0)
        decryptor = Cipher(algorithms.AES(key), modes.CTR(nonce)).decryptor()
        plaintext = decryptor.update(packet.encrypted) + decryptor.finalize()
        data = mesh_pb2.Data()
        try:
            data.ParseFromString(plaintext)
        except DecodeError:
            raise PacketError("data") from None
    else:
        raise PacketError("packet")
    if data.portnum == 0:
        raise PacketError("invalid_portnum")
    if not data.payload:
        raise PacketError("payload")
    if data.portnum not in SUPPORTED_PORTS:
        return DecodedPacket(node, packet.id, data.portnum, {}, False)
    if data.portnum == TELEMETRY_PORT:
        message = telemetry_pb2.Telemetry()
    elif data.portnum == POSITION_PORT:
        message = mesh_pb2.Position()
    else:
        # NODEINFO_APP carries User, NOT the radio/API NodeInfo container.
        message = mesh_pb2.User()
    try:
        message.ParseFromString(data.payload)
    except DecodeError:
        raise PacketError("payload") from None
    if not message.ListFields():
        raise PacketError("payload")
    if data.portnum == TELEMETRY_PORT:
        if message.WhichOneof("variant") is None:
            raise PacketError("payload")
        values = numeric_fields(message, "telemetry_")
    elif data.portnum == POSITION_PORT:
        validated = position_values(message)
        values = validated if export_position else {}
    else:
        info = mesh_pb2.NodeInfo(num=node, user=message)
        values = numeric_fields(info.user, "nodeinfo_")
    return DecodedPacket(node, packet.id, data.portnum, values, True)


METRIC_NAMES = schema_names(telemetry_pb2.Telemetry(), "telemetry_")
METRIC_NAMES |= schema_names(mesh_pb2.User(), "nodeinfo_")
METRIC_NAMES |= schema_names(mesh_pb2.Position(), "position_")
METRIC_NAMES -= {"position_latitude_i", "position_longitude_i"}
METRIC_NAMES |= {"position_latitude_degrees", "position_longitude_degrees"}
METRIC_NAMES |= {"last_packet_id", "last_seen_timestamp_seconds"}


@dataclass
class NodeState:
    values: dict[str, float] = field(default_factory=dict)
    packets: dict[str, int] = field(default_factory=dict)


class NodeCollector:
    def __init__(self, owner: "Exporter"):
        self.owner = owner

    def describe(self):
        # Describe names without sampling the clock or mutable state.
        yield GaugeMetricFamily("x1_exporter_uptime_seconds", "Monotonic exporter uptime")
        yield GaugeMetricFamily("x1_exporter_start_time_seconds", "Exporter Unix start time")
        for name in sorted(METRIC_NAMES):
            yield GaugeMetricFamily("meshtastic_x1_" + name, "Latest decoded " + name, labels=LABELS)
        yield CounterMetricFamily("meshtastic_x1_packets", "Accepted supported packets", labels=("node_id", "ingest_path", "portnum"))

    def collect(self):
        owner = self.owner
        yield GaugeMetricFamily("x1_exporter_uptime_seconds", "Monotonic exporter uptime", value=max(0, time.monotonic() - owner.started_monotonic))
        yield GaugeMetricFamily("x1_exporter_start_time_seconds", "Exporter Unix start time", value=owner.started_wall)
        with owner.lock:
            snapshot = [(node, dict(state.values), dict(state.packets)) for node, state in owner.nodes.items()]
        families = {name: GaugeMetricFamily("meshtastic_x1_" + name, "Latest decoded " + name, labels=LABELS) for name in METRIC_NAMES}
        packets = CounterMetricFamily("meshtastic_x1_packets", "Accepted supported packets", labels=("node_id", "ingest_path", "portnum"))
        for node, values, counts in snapshot:
            labels = (f"!{node:08x}", owner.ingest_path, owner.gateway_id)
            for name, value in values.items():
                families[name].add_metric(labels, value)
            for portnum, count in counts.items():
                packets.add_metric((labels[0], labels[1], portnum), count)
        yield from families.values()
        yield packets


class Exporter:
    """Single MQTT producer and concurrent scrapes; state bounded to 64 nodes.

    gateway_id is a fixed deployment label, NOT envelope.gateway_id, preventing
    an untrusted MQTT publisher from multiplying time series per node.
    """
    def __init__(self, key: bytes, *, registry: CollectorRegistry | None = None,
                 allowed_nodes: frozenset[int] | None = None, export_position: bool = True,
                 ingest_path: str = "android_mqtt", gateway_id: str = "!3b5405d2"):
        if len(key) not in (16, 32):
            raise ValueError("Invalid AES key length")
        if allowed_nodes is not None and (len(allowed_nodes) > MAX_TRACKED_NODES or any(not 0 < node <= 0xFFFFFFFF for node in allowed_nodes)):
            raise ValueError("Invalid node allowlist")
        for value in (ingest_path, gateway_id):
            if not re.fullmatch(r"[a-zA-Z0-9_!.:-]{1,64}", value):
                raise ValueError("Deployment labels must be 1..64 safe characters")
        self.key, self.allowed_nodes, self.export_position = key, allowed_nodes, export_position
        self.ingest_path, self.gateway_id = ingest_path, gateway_id
        self.registry = registry if registry is not None else CollectorRegistry()
        self.nodes: dict[int, NodeState] = {}
        self.lock = threading.Lock()
        self.started_wall, self.started_monotonic = time.time(), time.monotonic()
        self.connected = Gauge("x1_exporter_mqtt_connected", "MQTT subscribed connection state", registry=self.registry)
        self.reconnects = Counter("x1_exporter_mqtt_reconnects_total", "Successful MQTT connections after the first", registry=self.registry)
        self.success = Counter("x1_exporter_protobuf_decode_success_total", "Structurally valid protobuf packets", registry=self.registry)
        self.errors = Counter("x1_exporter_protobuf_decode_errors_total", "Rejected MQTT packets", ("reason",), registry=self.registry)
        self.unsupported = Counter("x1_exporter_unsupported_packets_total", "Unsupported application packets", ("portnum",), registry=self.registry)
        for reason in ERROR_REASONS:
            self.errors.labels(reason)
        for port in sorted(KNOWN_PORTS - SUPPORTED_PORTS - {0}):
            self.unsupported.labels(str(port))
        self.unsupported.labels("other")
        self.registry.register(NodeCollector(self))

    def process(self, payload: bytes, received_at: float) -> bool:
        if not math.isfinite(received_at):
            raise ValueError("Invalid reception timestamp")
        try:
            event = decode_envelope(payload, self.key, self.export_position)
            self.success.inc()
            if not event.supported:
                self.unsupported.labels(port_label(event.portnum)).inc()
                return False
            if self.allowed_nodes is not None and event.node not in self.allowed_nodes:
                raise PacketError("node_not_allowed")
            with self.lock:
                if event.node not in self.nodes:
                    if len(self.nodes) >= MAX_TRACKED_NODES:
                        raise PacketError("node_limit")
                    self.nodes[event.node] = NodeState()
                state = self.nodes[event.node]
                state.values.update(event.values)
                state.values["last_packet_id"] = event.packet_id
                state.values["last_seen_timestamp_seconds"] = received_at
                port = port_label(event.portnum)
                state.packets[port] = state.packets.get(port, 0) + 1
            return True
        except PacketError as error:
            self.errors.labels(error.reason).inc()
            return False


def secret_setting(env: Mapping[str, str], name: str) -> str:
    value, filename = env.get(name), env.get(name + "_FILE")
    if value is not None and filename:
        raise ValueError(f"Set only {name} or {name}_FILE")
    if filename:
        # Never include secret contents in exceptions or logs.
        try:
            value = Path(filename).read_text(encoding="utf-8").rstrip("\r\n")
        except (OSError, UnicodeError):
            raise ValueError(f"Cannot read {name}_FILE") from None
    if not value:
        raise ValueError(f"{name} or {name}_FILE is required")
    return value


@dataclass(frozen=True)
class Settings:
    host: str
    port: int
    username: str
    password: str = field(repr=False)
    key: bytes = field(repr=False)
    http_host: str = "127.0.0.1"
    http_port: int = 9108
    allowed_nodes: frozenset[int] | None = None
    export_position: bool = True
    ingest_path: str = "android_mqtt"
    gateway_id: str = "!3b5405d2"

    @classmethod
    def from_env(cls, env: Mapping[str, str]) -> "Settings":
        position = env.get("EXPORT_POSITION", "true").lower()
        if position not in {"true", "false"}:
            raise ValueError("EXPORT_POSITION must be true or false")
        host = env.get("MQTT_HOST", "mosquitto")
        username = env.get("MQTT_USERNAME", "x1_exporter")
        if not host or not username:
            raise ValueError("MQTT host and username cannot be empty")
        try:
            port, http_port = int(env.get("MQTT_PORT", "1883")), int(env.get("HTTP_PORT", "9108"))
        except ValueError:
            raise ValueError("MQTT_PORT and HTTP_PORT must be integers") from None
        if not 1 <= port <= 65535 or not 1 <= http_port <= 65535:
            raise ValueError("Ports must be in 1..65535")
        return cls(host, port, username, secret_setting(env, "MQTT_PASSWORD"),
                   parse_psk(secret_setting(env, "MESHTASTIC_PSK")),
                   env.get("HTTP_HOST", "127.0.0.1"), http_port,
                   parse_node_ids(env.get("ALLOWED_NODE_IDS", "")), position == "true",
                   env.get("INGEST_PATH", "android_mqtt"), env.get("GATEWAY_ID", "!3b5405d2"))


class MQTTBridge:
    def __init__(self, exporter: Exporter, settings: Settings):
        self.exporter = exporter
        self.settings = settings
        self.ever_connected = False
        self.client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="x1_exporter")
        self.client.username_pw_set(settings.username, settings.password)
        self.client.reconnect_delay_set(min_delay=1, max_delay=60)
        self.client.max_queued_messages_set(16)
        self.client.on_connect = self.on_connect
        self.client.on_disconnect = self.on_disconnect
        self.client.on_subscribe = self.on_subscribe
        self.client.on_message = self.on_message
        self.client.on_connect_fail = self.on_connect_fail

    def on_connect(self, client, userdata, flags, reason_code, properties):
        if reason_code.is_failure:
            self.exporter.connected.set(0)
            LOG.warning("MQTT connection refused")
            return
        if self.ever_connected:
            self.exporter.reconnects.inc()
        self.ever_connected = True
        result, _ = client.subscribe("msh/+/2/e/#", qos=0)
        if result != mqtt.MQTT_ERR_SUCCESS:
            self.exporter.connected.set(0)
            LOG.error("MQTT subscribe request failed")

    def on_subscribe(self, client, userdata, mid, reason_codes, properties):
        accepted = bool(reason_codes) and all(not code.is_failure for code in reason_codes)
        self.exporter.connected.set(int(accepted))
        if not accepted:
            LOG.error("MQTT subscription rejected")

    def on_disconnect(self, client, userdata, flags, reason_code, properties):
        self.exporter.connected.set(0)

    def on_connect_fail(self, client, userdata):
        self.exporter.connected.set(0)
        LOG.warning("MQTT connection failed; retrying with backoff")

    def on_message(self, client, userdata, message):
        # Never log topics, protobuf contents, credentials, or decrypted data.
        self.exporter.process(message.payload, time.time())

    def start(self):
        self.client.connect_async(self.settings.host, self.settings.port, keepalive=60)
        if self.client.loop_start() != mqtt.MQTT_ERR_SUCCESS:
            raise RuntimeError("Cannot start MQTT network loop")

    def stop(self):
        try:
            result = self.client.disconnect()
            if result not in (mqtt.MQTT_ERR_SUCCESS, mqtt.MQTT_ERR_NO_CONN):
                LOG.warning("MQTT disconnect failed")
        finally:
            self.client.loop_stop()
            self.exporter.connected.set(0)


def main() -> int:
    logging.basicConfig(level=logging.INFO, format="%(levelname)s %(message)s")
    try:
        settings = Settings.from_env(os.environ)
        exporter = Exporter(settings.key, allowed_nodes=settings.allowed_nodes,
                            export_position=settings.export_position,
                            ingest_path=settings.ingest_path, gateway_id=settings.gateway_id)
    except ValueError as error:
        LOG.error("Configuration error: %s", error)
        return 2
    stopped = threading.Event()
    for sig in (signal.SIGINT, signal.SIGTERM):
        signal.signal(sig, lambda signum, frame: stopped.set())
    bridge = MQTTBridge(exporter, settings)
    server = thread = None
    try:
        server, thread = start_http_server(settings.http_port, addr=settings.http_host, registry=exporter.registry)
        bridge.start()
        LOG.info("Exporter started; waiting for authenticated MQTT protobuf traffic")
        stopped.wait()
    except (OSError, RuntimeError, ValueError):
        LOG.error("Exporter IO startup/runtime failure")
        return 1
    finally:
        bridge.stop()
        if server is not None:
            server.shutdown()
            server.server_close()
        if thread is not None:
            thread.join(timeout=5)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
