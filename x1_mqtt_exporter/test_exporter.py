"""Offline tests only: no broker, HTTP listener, real keys, or credentials."""
import base64
import math
from pathlib import Path
import sys
from types import SimpleNamespace
from unittest.mock import Mock

import pytest
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from google.protobuf.descriptor import FieldDescriptor
from meshtastic.protobuf import mesh_pb2, mqtt_pb2, telemetry_pb2
from prometheus_client import generate_latest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import exporter as ex

KEY = bytes(range(16))  # Synthetic fixture, not a deployed channel key.
NODE = 0x3B5405D2
PACKET_ID = 0x12345678


def envelope(message=None, *, port=ex.TELEMETRY_PORT, node=NODE,
             packet_id=PACKET_ID, key=None, raw=None, gateway="!00000001"):
    message = message if message is not None else telemetry_pb2.Telemetry(
        time=1700000000, device_metrics=telemetry_pb2.DeviceMetrics(battery_level=87, voltage=4.1))
    data = mesh_pb2.Data(portnum=port, payload=message.SerializeToString() if raw is None else raw)
    packet = mesh_pb2.MeshPacket(id=packet_id)
    setattr(packet, "from", node)
    if key is None:
        packet.decoded.CopyFrom(data)
    else:
        # Independent construction: eight-byte LE packet ID, four-byte LE sender,
        # four zero counter bytes; does not call the exporter's nonce implementation.
        nonce = packet_id.to_bytes(8, "little") + node.to_bytes(4, "little") + bytes(4)
        encryptor = Cipher(algorithms.AES(key), modes.CTR(nonce)).encryptor()
        packet.encrypted = encryptor.update(data.SerializeToString()) + encryptor.finalize()
    return mqtt_pb2.ServiceEnvelope(packet=packet, channel_id="test", gateway_id=gateway).SerializeToString()


def sample(exporter, name, labels=None):
    return exporter.registry.get_sample_value(name, labels or {})


def node_labels(**extra):
    return {"node_id": "!3b5405d2", "ingest_path": "android_mqtt", "gateway_id": "!3b5405d2", **extra}


def test_default_psk_expansion():
    assert ex.parse_psk("AQ==").hex() == "d4f1bb3a20290759f0bcffabcf4e6901"


@pytest.mark.parametrize("length", [16, 32])
def test_exact_psk_lengths(length):
    key = bytes(range(length))
    assert ex.parse_psk(base64.b64encode(key).decode()) == key


@pytest.mark.parametrize("value", ["", "AA==", "Ag==", "AQ", " AQ==", "AQ==\n", "!!!!", "á", None,
                                       base64.b64encode(bytes(15)).decode(),
                                       base64.b64encode(bytes(24)).decode(),
                                       base64.b64encode(bytes(33)).decode()])
def test_invalid_psk_rejected(value):
    with pytest.raises(ValueError, match="MESHTASTIC_PSK"):
        ex.parse_psk(value)


@pytest.mark.parametrize("key", [None, bytes(range(16)), bytes(range(32))], ids=["plaintext", "aes128", "aes256"])
def test_protobuf_plaintext_and_aes_ctr(key):
    event = ex.decode_envelope(envelope(key=key), key or KEY)
    assert event.node == NODE
    assert event.packet_id == PACKET_ID
    assert event.values["telemetry_device_metrics_battery_level"] == 87
    assert event.values["telemetry_device_metrics_voltage"] == pytest.approx(4.1)
    assert event.supported


def test_exact_nonce_against_independent_ciphertext():
    nonce = bytes.fromhex("7856341200000000d205543b00000000")
    data = mesh_pb2.Data(portnum=ex.TELEMETRY_PORT, payload=telemetry_pb2.Telemetry(
        local_stats=telemetry_pb2.LocalStats(num_packets_rx=91)).SerializeToString())
    encryptor = Cipher(algorithms.AES(KEY), modes.CTR(nonce)).encryptor()
    packet = mesh_pb2.MeshPacket(id=PACKET_ID, encrypted=encryptor.update(data.SerializeToString()) + encryptor.finalize())
    setattr(packet, "from", NODE)
    wire = mqtt_pb2.ServiceEnvelope(packet=packet).SerializeToString()
    assert ex.decode_envelope(wire, KEY).values["telemetry_local_stats_num_packets_rx"] == 91


def fill_numeric(message):
    expected = {}
    for descriptor in message.DESCRIPTOR.fields:
        if descriptor.is_repeated:
            continue
        if descriptor.message_type:
            nested = getattr(message, descriptor.name)
            nested_expected = fill_numeric(nested)
            expected.update({descriptor.name.lower() + "_" + name: value for name, value in nested_expected.items()})
        elif descriptor.type not in (FieldDescriptor.TYPE_STRING, FieldDescriptor.TYPE_BYTES):
            if descriptor.type == FieldDescriptor.TYPE_ENUM:
                value = descriptor.enum_type.values[-1].number
            elif descriptor.type == FieldDescriptor.TYPE_BOOL:
                value = True
            else:
                value = 7
            setattr(message, descriptor.name, value)
            expected[descriptor.name.lower()] = float(value)
    return expected


@pytest.mark.parametrize("variant", ["device_metrics", "environment_metrics", "local_stats", "power_metrics", "air_quality_metrics", "health_metrics"])
def test_every_telemetry_field(variant):
    telemetry = telemetry_pb2.Telemetry(time=1700000000)
    group = getattr(telemetry, variant)
    group.SetInParent()
    expected = fill_numeric(group)
    wire = envelope(telemetry)
    event = ex.decode_envelope(wire, KEY)
    exporter = ex.Exporter(KEY)
    assert exporter.process(wire, 1700000001)
    for name, value in expected.items():
        metric = "telemetry_" + variant + "_" + name
        assert event.values[metric] == value
        assert sample(exporter, "meshtastic_x1_" + metric, node_labels()) == value
    assert event.values["telemetry_time"] == 1700000000


def test_optional_absence_not_exported_but_explicit_zero_is():
    telemetry = telemetry_pb2.Telemetry(device_metrics=telemetry_pb2.DeviceMetrics(battery_level=0))
    values = ex.decode_envelope(envelope(telemetry), KEY).values
    assert values["telemetry_device_metrics_battery_level"] == 0
    assert "telemetry_device_metrics_voltage" not in values


def test_local_stats_proto3_defaults():
    telemetry = telemetry_pb2.Telemetry()
    telemetry.local_stats.SetInParent()
    values = ex.decode_envelope(envelope(telemetry), KEY).values
    for descriptor in telemetry_pb2.LocalStats.DESCRIPTOR.fields:
        assert values["telemetry_local_stats_" + descriptor.name] == 0


def test_all_position_fields_and_scaling():
    position = mesh_pb2.Position()
    expected = fill_numeric(position)
    position.latitude_i, position.longitude_i, position.altitude = 356812345, 1397671234, -12
    expected.pop("latitude_i")
    expected.pop("longitude_i")
    expected["latitude_degrees"], expected["longitude_degrees"] = 35.6812345, 139.7671234
    expected["altitude"] = -12
    exporter = ex.Exporter(KEY)
    assert exporter.process(envelope(position, port=ex.POSITION_PORT), 1)
    for name, value in expected.items():
        assert sample(exporter, "meshtastic_x1_position_" + name, node_labels()) == pytest.approx(value)


def test_position_disabled_by_configuration():
    position = mesh_pb2.Position(latitude_i=1, longitude_i=2, altitude=3)
    exporter = ex.Exporter(KEY, export_position=False)
    assert exporter.process(envelope(position, port=ex.POSITION_PORT), 1)
    assert not any(name.startswith("position_") for name in exporter.nodes[NODE].values)
    assert sample(exporter, "meshtastic_x1_position_latitude_degrees", node_labels()) is None


@pytest.mark.parametrize("coordinate,value", [("latitude_i", 900000001), ("longitude_i", -1800000001)])
def test_invalid_position_rejected(coordinate, value):
    position = mesh_pb2.Position(**{coordinate: value})
    exporter = ex.Exporter(KEY)
    assert not exporter.process(envelope(position, port=ex.POSITION_PORT), 1)
    assert not exporter.nodes
    assert sample(exporter, "x1_exporter_protobuf_decode_errors_total", {"reason": "position"}) == 1


def test_nodeinfo_wire_user_not_container_and_no_names_as_labels():
    user = mesh_pb2.User(id="!3b5405d2", long_name="untrusted long name", short_name="X1", hw_model=1, role=1,
                         is_licensed=True, is_unmessagable=False)
    exporter = ex.Exporter(KEY)
    assert exporter.process(envelope(user, port=ex.NODEINFO_PORT), 2)
    for name in ("hw_model", "role", "is_licensed", "is_unmessagable"):
        assert sample(exporter, "meshtastic_x1_nodeinfo_" + name, node_labels()) == float(getattr(user, name))
    assert b"untrusted long name" not in generate_latest(exporter.registry)


def test_oversized_rejected_before_parse_and_exact_limit_allowed_to_parse():
    exporter = ex.Exporter(KEY)
    assert not exporter.process(b"x" * 4097, 1)
    assert not exporter.nodes
    assert sample(exporter, "x1_exporter_protobuf_decode_errors_total", {"reason": "oversized"}) == 1
    with pytest.raises(ex.PacketError) as failure:
        ex.decode_envelope(b"x" * 4096, KEY)
    assert failure.value.reason != "oversized"


def test_node_cap_and_existing_node_continues():
    exporter = ex.Exporter(KEY)
    for node in range(1, 65):
        assert exporter.process(envelope(node=node), 1)
    assert not exporter.process(envelope(node=65), 2)
    assert len(exporter.nodes) == 64
    assert exporter.process(envelope(node=1, packet_id=2), 3)
    assert exporter.nodes[1].values["last_packet_id"] == 2
    assert sample(exporter, "x1_exporter_protobuf_decode_errors_total", {"reason": "node_limit"}) == 1


def test_node_allowlist():
    exporter = ex.Exporter(KEY, allowed_nodes=ex.parse_node_ids("!3b5405d2"))
    assert exporter.process(envelope(), 1)
    assert not exporter.process(envelope(node=1), 2)
    assert len(exporter.nodes) == 1
    assert sample(exporter, "x1_exporter_protobuf_decode_errors_total", {"reason": "node_not_allowed"}) == 1


@pytest.mark.parametrize("value", ["!bad", "1", "!00000000", "!3b5405d2,", "nonsense"])
def test_bad_node_allowlist(value):
    with pytest.raises(ValueError):
        ex.parse_node_ids(value)


def test_allowlist_limit_and_optional_empty():
    assert ex.parse_node_ids("") is None
    assert ex.parse_node_ids("!3b5405d2,3B5405D2") == frozenset({NODE})
    with pytest.raises(ValueError):
        ex.parse_node_ids(",".join(f"!{node:08x}" for node in range(1, 66)))


def test_unknown_ports_have_bounded_labels_and_no_node_metrics():
    exporter = ex.Exporter(KEY)
    for port in (1, 10000, 10001, 10002):
        assert not exporter.process(envelope(port=port, raw=b"opaque"), 1)
    assert not exporter.nodes
    assert sample(exporter, "x1_exporter_unsupported_packets_total", {"portnum": "1"}) == 1
    assert sample(exporter, "x1_exporter_unsupported_packets_total", {"portnum": "other"}) == 3


def test_fixed_gateway_and_ingest_prevent_label_fanout():
    exporter = ex.Exporter(KEY)
    for index in range(100):
        assert exporter.process(envelope(gateway="untrusted/" + str(index), packet_id=index), index)
    assert len(exporter.nodes) == 1
    assert sample(exporter, "meshtastic_x1_last_packet_id", node_labels()) == 99
    assert sample(exporter, "meshtastic_x1_last_seen_timestamp_seconds", node_labels()) == 99
    for family in exporter.registry.collect():
        for measurement in family.samples:
            assert "last_packet_id" not in measurement.labels
            assert "last_seen_timestamp_seconds" not in measurement.labels
            assert "packet_id" not in measurement.labels
            if "gateway_id" in measurement.labels:
                assert measurement.labels["gateway_id"] == "!3b5405d2"
    assert sample(exporter, "meshtastic_x1_packets_total", {"node_id": "!3b5405d2", "ingest_path": "android_mqtt", "portnum": str(ex.TELEMETRY_PORT)}) == 100


@pytest.mark.parametrize("wire,reason", [
    (b"\xff", "envelope"), (b"", "packet"),
    (envelope(raw=b"\xff"), "payload"), (envelope(raw=b""), "payload"),
    (envelope(port=0), "invalid_portnum"), (envelope(node=0), "packet"),
    (envelope(telemetry_pb2.Telemetry(time=1)), "payload"),
])
def test_malformed_payloads_emit_no_node_metrics(wire, reason):
    exporter = ex.Exporter(KEY)
    assert not exporter.process(wire, 1)
    assert not exporter.nodes
    assert sample(exporter, "x1_exporter_protobuf_decode_errors_total", {"reason": reason}) == 1
    assert sample(exporter, "meshtastic_x1_last_seen_timestamp_seconds", node_labels()) is None


def test_encrypted_zero_port_and_missing_variant_rejected():
    exporter = ex.Exporter(KEY)
    assert not exporter.process(envelope(port=0, key=KEY), 1)
    packet = mesh_pb2.MeshPacket(id=1)
    setattr(packet, "from", NODE)
    assert not exporter.process(mqtt_pb2.ServiceEnvelope(packet=packet).SerializeToString(), 1)
    assert not exporter.nodes


def test_invalid_decrypted_protobuf_and_pki_rejected():
    nonce = PACKET_ID.to_bytes(8, "little") + NODE.to_bytes(4, "little") + bytes(4)
    encryptor = Cipher(algorithms.AES(KEY), modes.CTR(nonce)).encryptor()
    packet = mesh_pb2.MeshPacket(id=PACKET_ID, encrypted=encryptor.update(b"\xff") + encryptor.finalize())
    setattr(packet, "from", NODE)
    with pytest.raises(ex.PacketError, match="data"):
        ex.decode_envelope(mqtt_pb2.ServiceEnvelope(packet=packet).SerializeToString(), KEY)
    packet.pki_encrypted = True
    with pytest.raises(ex.PacketError, match="packet"):
        ex.decode_envelope(mqtt_pb2.ServiceEnvelope(packet=packet).SerializeToString(), KEY)


def test_nonfinite_values_rejected_atomically():
    exporter = ex.Exporter(KEY)
    message = telemetry_pb2.Telemetry(device_metrics=telemetry_pb2.DeviceMetrics(voltage=math.nan))
    assert not exporter.process(envelope(message), 1)
    assert not exporter.nodes
    assert sample(exporter, "x1_exporter_protobuf_decode_errors_total", {"reason": "nonfinite"}) == 1


def test_all_nine_requested_metrics_and_dynamic_uptime(monkeypatch):
    monkeypatch.setattr(ex.time, "time", lambda: 1700000000)
    monotonic = [100]
    monkeypatch.setattr(ex.time, "monotonic", lambda: monotonic[0])
    exporter = ex.Exporter(KEY)
    assert exporter.process(envelope(), 1700000001)
    bridge = ex.MQTTBridge(exporter, ex.Settings("mosquitto", 1883, "x1_exporter", "synthetic-test-password", KEY))
    client = Mock()
    client.subscribe.return_value = (ex.mqtt.MQTT_ERR_SUCCESS, 1)
    ok = SimpleNamespace(is_failure=False)
    bridge.on_connect(client, None, None, ok, None)
    bridge.on_subscribe(client, None, 1, [ok], None)
    bridge.on_disconnect(client, None, None, ok, None)
    bridge.on_connect(client, None, None, ok, None)
    bridge.on_subscribe(client, None, 1, [ok], None)
    assert sample(exporter, "x1_exporter_mqtt_connected") == 1
    assert sample(exporter, "x1_exporter_mqtt_reconnects_total") == 1
    assert sample(exporter, "x1_exporter_protobuf_decode_success_total") == 1
    assert sample(exporter, "x1_exporter_protobuf_decode_errors_total", {"reason": "payload"}) == 0
    assert sample(exporter, "x1_exporter_unsupported_packets_total", {"portnum": "other"}) == 0
    assert sample(exporter, "meshtastic_x1_last_seen_timestamp_seconds", node_labels()) == 1700000001
    assert sample(exporter, "meshtastic_x1_packets_total", {"node_id": "!3b5405d2", "ingest_path": "android_mqtt", "portnum": str(ex.TELEMETRY_PORT)}) == 1
    assert sample(exporter, "x1_exporter_start_time_seconds") == 1700000000
    assert sample(exporter, "x1_exporter_uptime_seconds") == 0
    monotonic[0] = 115
    assert sample(exporter, "x1_exporter_uptime_seconds") == 15
    monotonic[0] = 130
    assert sample(exporter, "x1_exporter_uptime_seconds") == 30


def test_mqtt_subscription_failure_stays_disconnected():
    exporter = ex.Exporter(KEY)
    bridge = ex.MQTTBridge(exporter, ex.Settings("mosquitto", 1883, "x1_exporter", "synthetic", KEY))
    client = Mock()
    client.subscribe.return_value = (ex.mqtt.MQTT_ERR_NO_CONN, 1)
    ok, bad = SimpleNamespace(is_failure=False), SimpleNamespace(is_failure=True)
    bridge.on_connect(client, None, None, bad, None)
    client.subscribe.assert_not_called()
    bridge.on_connect(client, None, None, ok, None)
    assert sample(exporter, "x1_exporter_mqtt_connected") == 0
    bridge.on_subscribe(client, None, 1, [bad], None)
    assert sample(exporter, "x1_exporter_mqtt_connected") == 0
    bridge.on_connect_fail(client, None)
    assert sample(exporter, "x1_exporter_mqtt_connected") == 0


def settings_env(**changes):
    return {"MQTT_PASSWORD": "synthetic-unit-test-password", "MESHTASTIC_PSK": base64.b64encode(KEY).decode(), **changes}


def test_settings_defaults_and_privacy_gate():
    settings = ex.Settings.from_env(settings_env())
    assert settings.host == "mosquitto"
    assert settings.http_host == "127.0.0.1"
    assert settings.export_position is True
    assert "synthetic-unit-test-password" not in repr(settings)
    assert ex.Settings.from_env(settings_env(EXPORT_POSITION="false")).export_position is False


@pytest.mark.parametrize("changes", [{"MESHTASTIC_PSK": "invalid"}, {"EXPORT_POSITION": "maybe"},
                                    {"MQTT_PORT": "bad"}, {"HTTP_PORT": "0"},
                                    {"MQTT_HOST": ""}, {"MQTT_USERNAME": ""},
                                    {"MQTT_PASSWORD": ""}])
def test_configuration_errors_fail_fast(changes):
    with pytest.raises(ValueError):
        ex.Settings.from_env(settings_env(**changes))


def test_secret_file_read_and_errors(monkeypatch):
    monkeypatch.setattr(ex.Path, "read_text", lambda self, **kwargs: "synthetic\n")
    assert ex.secret_setting({"MQTT_PASSWORD_FILE": "not-a-real-file"}, "MQTT_PASSWORD") == "synthetic"
    with pytest.raises(ValueError, match="Set only"):
        ex.secret_setting({"MQTT_PASSWORD_FILE": "unused", "MQTT_PASSWORD": "synthetic"}, "MQTT_PASSWORD")
    def fail(self, **kwargs):
        raise OSError("not exposed")
    monkeypatch.setattr(ex.Path, "read_text", fail)
    with pytest.raises(ValueError, match="Cannot read MQTT_PASSWORD_FILE"):
        ex.secret_setting({"MQTT_PASSWORD_FILE": "unused"}, "MQTT_PASSWORD")


def test_main_invalid_config_opens_no_io(monkeypatch):
    monkeypatch.setattr(ex.os, "environ", settings_env(MESHTASTIC_PSK="bad"))
    start = Mock()
    monkeypatch.setattr(ex, "start_http_server", start)
    assert ex.main() == 2
    start.assert_not_called()


def test_stack_static_constraints():
    root = Path(__file__).parent
    import yaml
    stack = yaml.safe_load((root / "compose.yaml").read_text(encoding="utf-8"))
    assert stack["services"]["mosquitto"]["ports"] == ["${TAILSCALE_IP:?required}:1883:1883"]
    assert stack["services"]["exporter"]["ports"] == ["${TAILSCALE_IP:?required}:9108:9108"]
    config = (root / "mosquitto" / "mosquitto.conf").read_text(encoding="utf-8")
    for setting in ("allow_anonymous false", "persistence false", "max_packet_size 4096", "password_file ", "acl_file "):
        assert setting in config
    acl = (root / "mosquitto" / "acl").read_text(encoding="utf-8")
    rules = [line.strip() for line in acl.splitlines() if line.strip() and not line.startswith("#")]
    assert rules == ["user x1_uplink", "topic write msh/+/2/e/#", "user x1_exporter", "topic read msh/+/2/e/#"]
    assert "USER 10001:10001" in (root / "Dockerfile").read_text(encoding="utf-8")
