#ifndef MESHTASTIC_LORA_DECODER_H
#define MESHTASTIC_LORA_DECODER_H

#include <array>
#include <cstddef>
#include <cstdint>

namespace x1 {
constexpr std::size_t MAX_TRACKED_NODES = 16;
constexpr std::size_t MAX_LORA_PACKET = 255;
constexpr std::size_t LORA_HEADER_SIZE = 16;
constexpr std::size_t MAX_DATA_SIZE = MAX_LORA_PACKET - LORA_HEADER_SIZE;
constexpr std::size_t MAX_FIELDS = 48;
constexpr std::size_t MAX_UNSUPPORTED_PORTS = 16;
constexpr unsigned MAX_PROTOBUF_DEPTH = 2;

struct LoRaHeader {
    std::uint32_t to = 0, from = 0, packet_id = 0;
    std::uint8_t flags = 0, hop_limit = 0, hop_start = 0;
    bool want_ack = false, via_mqtt = false;
    std::uint8_t channel_hash = 0, next_hop = 0, relay_node = 0;
};
bool parse_lora_header(const std::uint8_t *packet, std::size_t len, LoRaHeader &out);
void build_meshtastic_nonce(std::uint64_t packet_id, std::uint32_t from,
                            std::uint8_t (&nonce)[16]);
// Only the public default shorthand 0x01, AES-128 and AES-256 are supported.
// On failure key is zeroed and key_len is zero. Input/output must not alias.
bool expand_psk(const std::uint8_t *psk, std::size_t len,
                std::uint8_t (&key)[32], std::size_t &key_len);

enum class DecodeError : std::uint8_t {
    None, InvalidLength, Truncated, VarintOverflow, InvalidTag, InvalidWireType,
    WrongWireType, ValueOutOfRange, InvalidPort, MissingPayload, StringTooLong,
    InvalidString, NonFinite, DepthExceeded, Header, Decrypt, Radio, Channel,
    Count
};
const char *decode_error_name(DecodeError error);
enum class PacketKind : std::uint8_t { Unsupported, Telemetry, Position, NodeInfo };
enum class TelemetryKind : std::uint8_t {
    None, Device, Environment, AirQuality, Power, LocalStats, Health, Count
};
// Field numbers index this fixed array; absent is distinct from explicitly zero.
struct FieldValues {
    std::array<double, MAX_FIELDS> value{};
    std::uint64_t present = 0;
    bool has(unsigned field) const;
    void set(unsigned field, double v);
    void merge(const FieldValues &other);
};
struct NodeInfo {
    char id[40]{};
    char long_name[40]{};
    char short_name[8]{};
    std::uint32_t hw_model = 0, role = 0;
    bool is_licensed = false, is_unmessagable = false;
    std::uint16_t present = 0;
};
struct DecodedData {
    std::uint32_t portnum = 0;
    PacketKind kind = PacketKind::Unsupported;
    TelemetryKind telemetry_kind = TelemetryKind::None;
    std::uint32_t telemetry_time = 0;
    bool has_telemetry_time = false;
    FieldValues fields{};
    NodeInfo node_info{};
};
// Decodes plaintext Data, not MeshPacket. AES-CTR IS UNAUTHENTICATED: a valid
// protobuf is NOT proof of sender identity, integrity, or the correct PSK.
// Data=depth 0, application=1, telemetry oneof=2; unknown bytes stay opaque.
// Transactional: out is reset on error; no input pointers retained, no heap use.
DecodeError decode_meshtastic_data(const std::uint8_t *data, std::size_t len,
                                  DecodedData &out);

struct NodeRecord {
    bool used = false;
    std::uint32_t node_id = 0;
    LoRaHeader header{};
    double rssi = 0, snr = 0;
    std::uint64_t last_seen = 0, packets = 0;
    std::array<FieldValues, static_cast<std::size_t>(TelemetryKind::Count)> telemetry{};
    FieldValues position{};
    NodeInfo node_info{};
    bool has_node_info = false;
};
struct UnsupportedCounter { std::uint32_t portnum = 0; std::uint64_t packets = 0; };
struct ExporterStats {
    bool radio_ready = false;
    std::uint64_t rx_packets = 0, decode_success = 0;
    std::array<std::uint64_t, static_cast<std::size_t>(DecodeError::Count)> errors{};
    std::array<UnsupportedCounter, MAX_UNSUPPORTED_PORTS> unsupported{};
    std::uint64_t unsupported_other = 0, nodes_dropped = 0;
};
class NodeStore {
public:
    // Empty allowlist permits all; invalid lists fail closed. Configure before RX.
    // Reconfiguration clears nodes, but keeps exporter lifetime counters.
    bool set_allowlist(const std::uint32_t *ids, std::size_t count);
    void record_rx(); // Exactly once per RF receive, including rejected packets.
    void record_error(DecodeError error);
    // Call only with successfully decoded Data. RF metadata and node data are
    // retained for allowed recognized applications; unsupported only counts.
    bool observe(const LoRaHeader &header, const DecodedData &data,
                 double rssi, double snr, std::uint64_t timestamp);
    std::size_t size() const;
    const std::array<NodeRecord, MAX_TRACKED_NODES> &nodes() const { return nodes_; }
    ExporterStats &stats() { return stats_; }
    const ExporterStats &stats() const { return stats_; }
private:
    std::array<NodeRecord, MAX_TRACKED_NODES> nodes_{};
    std::array<std::uint32_t, MAX_TRACKED_NODES> allowlist_{};
    std::size_t allowlist_size_ = 0;
    bool allowlist_valid_ = true;
    ExporterStats stats_{};
};
struct FormatOptions {
    const char *gateway_id = "unknown";
    bool export_position = false; // Opt in: precise coordinates are sensitive.
    std::uint64_t uptime_seconds = 0;
};
using MetricSink = bool (*)(const char *text, std::size_t len, void *context);
// Streaming, fixed stack scratch space. Sink false stops formatting immediately.
bool format_x1_metrics(const NodeStore &store, const FormatOptions &options,
                       MetricSink sink, void *context);
// NUL terminated, including failure if capacity>0. Never silently truncates:
// false means do not serve the partial buffer. written excludes the terminator.
bool format_x1_metrics(const NodeStore &store, const FormatOptions &options,
                       char *buffer, std::size_t capacity, std::size_t &written);
} // namespace x1
#endif
