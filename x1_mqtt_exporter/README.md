# X1 Protobuf MQTT exporter

SenseCAP MeshTracker X1 (`!3b5405d2`, firmware 2.7.23) → Android MQTT uplink → authenticated Tailnet Mosquitto → Python exporter → vmagent → VictoriaMetrics. MQTT carries binary Meshtastic `ServiceEnvelope` protobuf, **not JSON**. No radio/serial connection is needed by this exporter.

## Prerequisites and setup

Deploy on the Tailscale-connected Docker host `docker.tigris-tailor.ts.net`, using Docker Compose v2, an installed `mosquitto_passwd` utility, and permission to configure Tailnet ACLs. Both the Android uplink and vmagent must be able to reach that host over Tailscale. Do not expose either port through a public reverse proxy, Funnel, router forwarding, or an additional Docker port mapping.

1. In this directory, copy `.env.example` to `.env`. Set `TAILSCALE_IP` to **this Docker host's actual Tailscale IPv4 address**, not a hostname, wildcard, public, or LAN address. Compose fails when it is unset, but cannot prove that an address belongs to Tailscale. Keep the source-node allowlist `ALLOWED_NODE_IDS=!3b5405d2`, or explicitly choose additional nodes (at most 64).
2. Create a local, untracked `secrets/` directory with access limited to the deployment operator. Generate a Mosquitto password database interactively; never pass passwords in command-line arguments:

   ```sh
   mkdir -m 700 secrets
   mosquitto_passwd -c secrets/mosquitto_passwords x1_uplink
   mosquitto_passwd secrets/mosquitto_passwords x1_exporter
   ```

   Use distinct strong passwords. `-c` is only used for the first user because it replaces the file. If the host has no utility, run it in an interactive `eclipse-mosquitto:2.0` container with **only this `secrets/` directory** bind-mounted; do not start the production stack to generate credentials.
3. Using a trusted local editor or a secret manager, write the `x1_exporter` password alone into `secrets/exporter_mqtt_password`, and the channel's base64 AES PSK alone into `secrets/meshtastic_psk`. A trailing newline is accepted for secret files. Never copy actual secrets into tracked files, terminal logs, or support requests. Make the mounted files readable to container UID 10001 (exporter) and the broker's Mosquitto user. For a simple Linux single-operator setup, the enclosing directory can remain mode `0700` and the individually mounted files mode `0444`; the directory prevents other host users from traversing to them. Prefer explicit ownership/ACLs where available. Compose local secrets are bind-mounted files, **not encrypted storage**, and may not honor requested UID/mode remapping. Verify access on the deployment platform without printing file contents.
4. Restrict Tailnet policy to permit the Android uplink → broker TCP 1883 and the collector → exporter TCP 9108. DNS names and port binding alone are not access control. Ports are plaintext inside the host/container network; Tailscale encrypts the remote transport. Never configure remote clients with a non-Tailnet address.
5. Validate and start from this directory:

   ```sh
   docker compose config --quiet
   docker compose up -d --build
   docker compose logs --tail=30 exporter mosquitto
   ```

   This step performs deployment and must be run by the operator, not by the offline tests. `mqtt_connected` becomes 1 only after the subscription is acknowledged. The exporter retries unavailable MQTT with 1–60 second backoff.

## Android/X1 uplink

Configure the existing Android MQTT uplink for `docker.tigris-tailor.ts.net:1883`, username `x1_uplink`, and its broker password. Enable the **protobuf/encrypted** Meshtastic MQTT path under `msh/<region>/2/e/...` with channel uplink enabled; do not enable JSON output in place of protobuf. The exporter subscribes to `msh/+/2/e/#`; it also accepts an envelope containing an already-decoded `MeshPacket.decoded` on that path. This stack does not supply an Android publisher or alter device settings. Confirm the Android app/firmware's uplink behavior on the actual device.

`x1_uplink` can **only write** this topic subtree; `x1_exporter` can **only read** it. There are no global ACL rules, anonymous access, broker persistence, public broker defaults, or outbound MQTT bridge. The broker enforces `max_packet_size 4096` on the **whole MQTT packet**, so its effective payload limit is slightly less than 4096 after topic/protocol overhead. The decoder separately rejects payloads larger than 4096 bytes before protobuf parsing.

## PSK and trust boundaries

- Startup requires `MESHTASTIC_PSK` or `MESHTASTIC_PSK_FILE`; do not configure both. Only strict base64 decoding to exactly 16 or 32 bytes is accepted, plus the explicit Meshtastic one-byte index `AQ==`, which expands to the well-known public default key `d4f1bb3a20290759f0bcffabcf4e6901`. Other short indexes, empty values, whitespace, malformed base64, and AES-192 are rejected before opening network listeners. Use a **private** channel PSK in production.
- AES-CTR nonce is exactly `struct.pack("<QII", packet_id, from_node, 0)` (16 bytes). PKI/direct-message encryption is unsupported and rejected.
- **CTR provides no authentication.** A successfully parsed protobuf, allowlisted node ID, or gateway label is not proof of sender identity. Authorized publishers can spoof readings and sender IDs. Validation does not prevent deliberate forgery; this is an observability feed, not an authorization or safety-control input.
- Empty/malformed envelopes, invalid decoded Data (including `portnum==0`), empty/invalid application payloads, nonfinite numeric readings, and out-of-range coordinates do not create or update node metrics. Unknown applications increment the bounded unsupported-port counter without creating node series. Protobuf unknown fields remain forward-compatible; an unknown-only supported application payload is rejected when it has no recognized fields.
- `ALLOWED_NODE_IDS` is optional, comma-separated eight-digit hex IDs, with optional `!`. Without it, the first 64 valid supported source nodes are retained per process; later new nodes are rejected. Existing nodes continue updating. There is no eviction, expiry, replay rejection, or packet deduplication. Duplicates increase packet counters; old/replayed packets can replace latest values. Restart clears state and counters.
- The only node labels are `node_id`, fixed configured `ingest_path` (default `android_mqtt`), and fixed configured `gateway_id` (default `!3b5405d2`). `envelope.gateway_id` and channel/name strings are deliberately **not** labels, preventing per-node gateway/channel/name fanout. Packet counters additionally use a finite `portnum` domain; unknown numeric enum values collapse to `other`. Error reasons are a fixed finite set.

## Decoding and metric naming

`decode_envelope()` is a pure protobuf/AES transformation. `Exporter.process()` owns bounded state and counters; `MQTTBridge` and `main()` own network, signal, clock, and secret-file IO. Scrapes take a locked snapshot. All numeric protobuf scalar fields in the pinned schema are exported as gauge values; optional fields are absent until present. Proto3 scalars without presence (notably LocalStats) necessarily include zero defaults. Latest readings persist until updated or the exporter restarts. Names are lowercased; no dynamic protobuf text becomes a metric name.

| Application | Metrics |
| --- | --- |
| Telemetry | `meshtastic_x1_telemetry_time` and `meshtastic_x1_telemetry_<variant>_<field>` for **every numeric field** in `device_metrics`, `environment_metrics`, `local_stats`, `power_metrics`, `air_quality_metrics`, and `health_metrics`. The pinned schema's additional numeric telemetry variants are also covered. Examples: `device_metrics_battery_level`, `device_metrics_voltage`, `environment_metrics_temperature`, `local_stats_num_packets_rx`, `power_metrics_ch1_voltage`, `air_quality_metrics_co2`, `health_metrics_spo2`. |
| Position | `meshtastic_x1_position_<field>` for all numeric fields. `latitude_i`/`longitude_i` become `latitude_degrees`/`longitude_degrees` by dividing by 1e7; other values retain protobuf-native units. Set `EXPORT_POSITION=false` to suppress **all** position fields; default is `true`. This also suppresses nested position fields under other payloads (none are emitted by NODEINFO_APP). |
| NodeInfo | On-air `NODEINFO_APP` contains **User**, not the API `NodeInfo` container. It is decoded into the sender's NodeInfo user record; numeric `meshtastic_x1_nodeinfo_<field>` gauges include hardware model, role, and flags. Names, IDs inside User, MAC addresses, and public-key bytes are not exported. Source identity always comes from `MeshPacket.from`. |

Last packet ID is `meshtastic_x1_last_packet_id{node_id,ingest_path,gateway_id}` as a **gauge value**, never a label. Last seen uses the exporter's local reception Unix time, not the sender's clock. Firmware-reported cumulative values such as local packet counts remain gauges, because the device can reboot/reset.

The request describes “7 self-metrics” but enumerates **9 names**; all nine are implemented:

- `x1_exporter_mqtt_connected` — subscribed connection gauge.
- `x1_exporter_mqtt_reconnects_total` — successful broker connections after the first, not failed connection attempts.
- `x1_exporter_protobuf_decode_success_total` — structurally valid decoded packets, including unsupported applications and valid packets subsequently rejected by allowlist/cap.
- `x1_exporter_protobuf_decode_errors_total{reason}` — decode and admission rejections; one fixed reason per rejection. Admission rejection can increment both success and errors.
- `x1_exporter_unsupported_packets_total{portnum}` — unsupported applications; unknown enum integers use `other`.
- `meshtastic_x1_last_seen_timestamp_seconds{node_id,ingest_path,gateway_id}` — reception-time gauge value.
- `meshtastic_x1_packets_total{node_id,ingest_path,portnum}` — accepted supported packets, including position packets when position export is disabled.
- `x1_exporter_uptime_seconds` — **dynamic** monotonic uptime computed by a custom collector on every scrape, even without MQTT traffic.
- `x1_exporter_start_time_seconds` — process start Unix time.

## vmagent and checks

Merge the job from [`vmagent.snippet.yml`](vmagent.snippet.yml) into the existing vmagent scrape config on `docker.tigris-tailor.ts.net:8429`. Keep its existing `-remoteWrite.url=http://db.tigris-tailor.ts.net:8428/api/v1/write`; the snippet is not a replacement vmagent deployment. The exporter does not send remote-write traffic itself.

From a Tailnet-authorized collector, inspect `http://docker.tigris-tailor.ts.net:9108/metrics`. A minimal query is `x1_exporter_mqtt_connected`; use `meshtastic_x1_last_seen_timestamp_seconds` to distinguish a connected-but-idle uplink. Position is sensitive personal data: turn export off if not required, and apply appropriate VictoriaMetrics access and retention policy.

Offline unit tests use Python plus the pinned runtime requirements, pytest, and PyYAML:

```sh
python -m pip install -r requirements.txt pytest pyyaml
python -m pytest test_exporter.py
```

Repository acceptance command from `C:\Users\letwir\repo\repo\esp32`:

```powershell
& 'C:\Users\letwir\.gemini\antigravity-cli\brain\231e88c6-3b11-4ffa-b35b-bc3767158213\scratch\.venv\Scripts\pytest.exe' x1_mqtt_exporter/test_exporter.py
```

Tests use only synthetic packets/keys and mocks; no real credentials, network connections, or device access. Docker image build, live Mosquitto authorization, actual Android traffic, Tailnet ACL enforcement, and the vmagent remote-write chain require operator-side integration validation. Only `exporter.py` and `requirements.txt` enter the Docker build context; `.env`, secret files, and tests are excluded.

---

## Docker Swarm + NAS (`W:\mqtt_exporter\`) 運用・初期設定ガイド

本構成では、`docker.tigris-tailor.ts.net`（単一ノード Docker Swarm）上で設定・データ領域を NAS（Windows `W:\mqtt_exporter\` = Linux `/mnt/NAS/D/mqtt_exporter/`）へ外出しし、認証情報のみ Docker Swarm の暗号化 Secret（`docker secret`）で管理します。

- **外出し構成**:
  - `W:\mqtt_exporter\docker-compose.yaml`（Swarm スタック定義）
  - `W:\mqtt_exporter\mosquitto\{mosquitto.conf, acl}`（Mosquitto 設定・ACL）
  - `W:\mqtt_exporter\data\`（Mosquitto 永続化領域。既定は `persistence false` のため空）
  - `W:\mqtt_exporter\exporter\{Dockerfile, exporter.py, requirements.txt}`（ローカルビルド用ソース）
- **認証情報を NAS に置かない理由**: `/mnt/NAS/D` は `file_mode=0777` の CIFS マウントのため、平文パスワードや PSK を NAS 上に置かず、Swarm Raft 暗号化 Secret（`/run/secrets/*`, `mode: 0400`）を使用します。

### 1. 初回イメージビルド（`ssh docker`）

Docker Swarm の `docker stack deploy` は `build:` を解釈しないため、先にローカルイメージをビルドします。

```bash
docker build -t x1_mqtt_exporter:latest /mnt/NAS/D/mqtt_exporter/exporter
```

### 2. Swarm Secret の初回登録（`ssh docker`）

```bash
# 1. Mosquitto パスワードファイルを一時領域で対話作成
TMPDIR=$(mktemp -d)
docker run --rm -it -v "$TMPDIR:/tmp/sec" eclipse-mosquitto:2.0 \
  mosquitto_passwd -c /tmp/sec/mosquitto_passwords x1_uplink
docker run --rm -it -v "$TMPDIR:/tmp/sec" eclipse-mosquitto:2.0 \
  mosquitto_passwd /tmp/sec/mosquitto_passwords x1_exporter

# 2. Swarm Secret として登録し一時ファイルを削除
docker secret create mosquitto_passwords "$TMPDIR/mosquitto_passwords"
rm -rf "$TMPDIR"

# x1_exporter 用パスワードを登録（上で設定した x1_exporter と同一）
read -rsp "x1_exporter password: " EXP_PW; echo
printf '%s' "$EXP_PW" | docker secret create exporter_mqtt_password -
unset EXP_PW

# Meshtastic チャンネル PSK（Base64: デフォルトチャンネルなら AQ==、独自キーは16/32バイト）
read -rsp "Meshtastic PSK (base64, default AQ==): " MESH_PSK; echo
printf '%s' "$MESH_PSK" | docker secret create meshtastic_psk -
unset MESH_PSK
```

> Secret を作り直す場合（Swarm Secret は使用中のまま変更不可）:
> ```bash
> docker stack rm mqtt_exporter
> sleep 5
> docker secret rm meshtastic_psk   # 変更したい Secret 名
> # 再度 docker secret create ... を実行
> docker stack deploy -c /mnt/NAS/D/mqtt_exporter/docker-compose.yaml mqtt_exporter
> ```

### 3. Swarm スタック起動と動作確認

```bash
docker stack deploy -c /mnt/NAS/D/mqtt_exporter/docker-compose.yaml mqtt_exporter
docker stack ps mqtt_exporter
curl -s http://127.0.0.1:9108/metrics | grep -E 'x1_exporter_mqtt_connected|x1_exporter_uptime_seconds'
```

`x1_exporter_mqtt_connected 1` が返れば Mosquitto との接続・購読は正常です。

### 4. vmagent 登録と ESP32S3 Sense Wio1262 とのメトリクス合一

`/mnt/NAS/D/database/victoriametrics/vmagent.yml` に `sensecap-x1-mqtt` ジョブを追加し、`metric_relabel_configs` で `meshtastic_x1_telemetry_*` / `meshtastic_x1_position_*` を自宅側 ESP32（`sensecap-x1-lora`, `ingest_path="esp32_lora"`）と同一のメトリクス名（`meshtastic_x1_device_*`, `meshtastic_x1_environment_*`, `meshtastic_x1_local_stats_*`, `meshtastic_x1_position_*`, `meshtastic_x1_health_*`）へ統一しています。

設定変更後のホットリロード:

```bash
curl -fsS -X POST http://127.0.0.1:8429/-/reload
curl -fsS http://127.0.0.1:8429/targets | grep -A 2 'sensecap-x1-mqtt'
```

### 5. 公式 Meshtastic Android APK の MQTT 設定

Android 端末で Tailscale を有効化した状態で、公式 Meshtastic APK の MQTT 設定を以下にします。

| 項目 | 設定値 | 補足 |
| :--- | :--- | :--- |
| **MQTT Enabled** | `ON` | |
| **Server Address** | `docker.tigris-tailor.ts.net` | 名前解決しない場合は `100.84.48.65` |
| **Username** | `x1_uplink` | ACL により `msh/+/2/e/#` 書き込み専用 |
| **Password** | `x1_uplink` 用に設定したパスワード | |
| **Encryption Enabled** | `ON` | 暗号化 protobuf (`msh/+/2/e/#`) 必須 |
| **JSON Enabled** | `OFF` | バイナリ protobuf 専用 |
| **TLS Enabled** | `OFF` | Tailscale 暗号化経路上で `:1883` 平文 MQTT を使用 |
| **Proxy to Client Enabled** | `ON` | X1 → BLE → Android 回線で転送するため必須 |
| **Root topic** | `msh/JP`（既定） | `msh/+/2/e/#` に一致 |
| **Channels → 対象チャンネル → Uplink Enabled** | `ON` | 有効にしないとパケットが送信されない |

