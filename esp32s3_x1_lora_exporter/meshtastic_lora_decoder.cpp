#include "meshtastic_lora_decoder.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <limits>

namespace x1 {
namespace {
std::uint32_t le32(const std::uint8_t *p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}
double signed32(std::uint32_t v) {
    return v <= 0x7fffffffU ? double(v) : double(std::int64_t(v) - 0x100000000LL);
}
struct Field {
    unsigned number = 0, wire = 0;
    std::uint64_t integer = 0;
    const std::uint8_t *bytes = nullptr;
    std::size_t length = 0;
};
class Reader {
public:
    Reader(const std::uint8_t *p, std::size_t n, unsigned depth)
        : p_(p), remaining_(n) {
        if (depth > MAX_PROTOBUF_DEPTH) error = DecodeError::DepthExceeded;
    }
    bool next(Field &f) {
        if (error != DecodeError::None || remaining_ == 0) return false;
        f = Field{};
        std::uint64_t tag = 0;
        if (!varint(tag)) return false;
        if ((tag >> 3) == 0 || (tag >> 3) > 0x1fffffffU) {
            error = DecodeError::InvalidTag;
            return false;
        }
        f.number = unsigned(tag >> 3);
        f.wire = unsigned(tag & 7);
        if (f.wire == 0) return varint(f.integer);
        if (f.wire == 1 || f.wire == 5) {
            const std::size_t n = f.wire == 1 ? 8 : 4;
            if (remaining_ < n) return fail(DecodeError::Truncated);
            for (std::size_t i = 0; i < n; ++i) f.integer |= std::uint64_t(p_[i]) << (8 * i);
            p_ += n;
            remaining_ -= n;
            return true;
        }
        if (f.wire == 2) {
            std::uint64_t n = 0;
            if (!varint(n)) return false;
            if (n > remaining_) return fail(DecodeError::Truncated);
            f.bytes = p_;
            f.length = static_cast<std::size_t>(n);
            p_ += f.length;
            remaining_ -= f.length;
            return true;
        }
        // Groups (3/4) are deliberately rejected: no recursive skip path.
        return fail(DecodeError::InvalidWireType);
    }
    DecodeError error = DecodeError::None;
private:
    bool fail(DecodeError e) { error = e; return false; }
    bool varint(std::uint64_t &v) {
        v = 0;
        for (unsigned i = 0; i < 10; ++i) {
            if (remaining_ == 0) return fail(DecodeError::Truncated);
            const auto byte = *p_++;
            --remaining_;
            if (i == 9 && byte > 1) return fail(DecodeError::VarintOverflow);
            v |= std::uint64_t(byte & 0x7f) << (7 * i);
            if ((byte & 0x80) == 0) return true;
        }
        return fail(DecodeError::VarintOverflow);
    }
    const std::uint8_t *p_;
    std::size_t remaining_;
};
enum class Encoding { UInt, Int, Zigzag, Fixed, SFixed, Float };
struct Spec { unsigned field; const char *name; Encoding encoding; };
#define U(n, name) {n, name, Encoding::UInt}
#define I(n, name) {n, name, Encoding::Int}
#define F(n, name) {n, name, Encoding::Float}
constexpr Spec device[] = {
    U(1,"battery_level_percent"), F(2,"voltage_volts"), F(3,"channel_utilization_percent"),
    F(4,"air_util_tx_percent"), U(5,"uptime_seconds")
};
constexpr Spec environment[] = {
    F(1,"temperature_celsius"), F(2,"relative_humidity_percent"), F(3,"barometric_pressure_hpa"),
    F(4,"gas_resistance_ohms"), F(5,"voltage_volts"), F(6,"current_milliamps"), U(7,"iaq"),
    F(8,"distance_mm"), F(9,"lux"), F(10,"white_lux"), F(11,"ir_lux"), F(12,"uv_lux"),
    U(13,"wind_direction_degrees"), F(14,"wind_speed_mps"), F(15,"weight_kg"),
    F(16,"wind_gust_mps"), F(17,"wind_lull_mps"), F(18,"radiation_microsieverts_per_hour"),
    F(19,"rainfall_1h_mm"), F(20,"rainfall_24h_mm"), U(21,"soil_moisture_percent"),
    F(22,"soil_temperature_celsius"), F(23,"one_wire_temperature_celsius"),
    F(24,"adc_voltage_ch0_volts"), F(25,"adc_voltage_ch1_volts"), F(26,"adc_voltage_ch2_volts"),
    F(27,"adc_voltage_ch3_volts"), F(28,"adc_voltage_ch4_volts"), F(29,"adc_voltage_ch5_volts"),
    F(30,"adc_voltage_ch6_volts"), F(31,"adc_voltage_ch7_volts"),
    F(32,"one_wire_temperature_ch0_celsius"), F(33,"one_wire_temperature_ch1_celsius"),
    F(34,"one_wire_temperature_ch2_celsius"), F(35,"one_wire_temperature_ch3_celsius"),
    F(36,"one_wire_temperature_ch4_celsius"), F(37,"one_wire_temperature_ch5_celsius"),
    F(38,"one_wire_temperature_ch6_celsius"), F(39,"one_wire_temperature_ch7_celsius"),
    U(40,"lightning_strike_count_1h"), F(41,"lightning_distance_km")
};
constexpr Spec air[] = {
    U(1,"pm1_0_standard_ug_m3"), U(2,"pm2_5_standard_ug_m3"), U(3,"pm10_standard_ug_m3"),
    U(4,"pm1_0_environmental_ug_m3"), U(5,"pm2_5_environmental_ug_m3"), U(6,"pm10_environmental_ug_m3"),
    U(7,"particles_0_3um"), U(8,"particles_0_5um"), U(9,"particles_1_0um"),
    U(10,"particles_2_5um"), U(11,"particles_5_0um"), U(12,"particles_10_0um"), U(13,"co2_ppm"),
    F(14,"co2_temperature_celsius"), F(15,"co2_humidity_percent"), F(16,"formaldehyde_ppb"),
    F(17,"form_humidity_percent"), F(18,"form_temperature_celsius"), U(19,"pm4_0_standard_ug_m3"),
    U(20,"particles_4_0um"), F(21,"pm_temperature_celsius"), F(22,"pm_humidity_percent"),
    F(23,"pm_voc_index"), F(24,"pm_nox_index"), F(25,"particles_tps_um"), U(26,"pm_status_flags")
};
constexpr Spec power[] = {
    F(1,"ch1_voltage_volts"), F(2,"ch1_current_milliamps"),
    F(3,"ch2_voltage_volts"), F(4,"ch2_current_milliamps"),
    F(5,"ch3_voltage_volts"), F(6,"ch3_current_milliamps"),
    F(7,"ch4_voltage_volts"), F(8,"ch4_current_milliamps"),
    F(9,"ch5_voltage_volts"), F(10,"ch5_current_milliamps"),
    F(11,"ch6_voltage_volts"), F(12,"ch6_current_milliamps"),
    F(13,"ch7_voltage_volts"), F(14,"ch7_current_milliamps"),
    F(15,"ch8_voltage_volts"), F(16,"ch8_current_milliamps")
};
constexpr Spec local[] = {
    U(1,"uptime_seconds"), F(2,"channel_utilization_percent"), F(3,"air_util_tx_percent"),
    U(4,"num_packets_tx"), U(5,"num_packets_rx"), U(6,"num_packets_rx_bad"),
    U(7,"num_online_nodes"), U(8,"num_total_nodes"), U(9,"num_rx_dupe"),
    U(10,"num_tx_relay"), U(11,"num_tx_relay_canceled"), U(12,"heap_total_bytes"),
    U(13,"heap_free_bytes"), U(14,"num_tx_dropped"), I(15,"noise_floor_dbm")
};
constexpr Spec health[] = { U(1,"heart_bpm"), U(2,"spo2_percent"), F(3,"temperature_celsius") };
constexpr Spec position[] = {
    {1,"latitude_degrees",Encoding::SFixed}, {2,"longitude_degrees",Encoding::SFixed},
    I(3,"altitude_meters"), {4,"time_seconds",Encoding::Fixed},
    U(5,"location_source"), U(6,"altitude_source"), {7,"timestamp_seconds",Encoding::Fixed},
    I(8,"timestamp_millis_adjust"), {9,"altitude_hae_meters",Encoding::Zigzag},
    {10,"altitude_geoidal_separation_meters",Encoding::Zigzag},
    U(11,"pdop"), U(12,"hdop"), U(13,"vdop"), U(14,"gps_accuracy_mm"),
    U(15,"ground_speed_mps"), U(16,"ground_track_degrees"), U(17,"fix_quality"),
    U(18,"fix_type"), U(19,"sats_in_view"), U(20,"sensor_id"), U(21,"next_update_seconds"),
    U(22,"seq_number"), U(23,"precision_bits")
};
#undef U
#undef I
#undef F
struct Specs { const Spec *spec = nullptr; std::size_t count = 0; const char *prefix = ""; };
template<std::size_t N> constexpr Specs specs(const Spec (&s)[N], const char *prefix) {
    return {s, N, prefix};
}
Specs telemetry_specs(TelemetryKind kind) {
    switch (kind) {
    case TelemetryKind::Device: return specs(device,"device");
    case TelemetryKind::Environment: return specs(environment,"environment");
    case TelemetryKind::AirQuality: return specs(air,"air_quality");
    case TelemetryKind::Power: return specs(power,"power");
    case TelemetryKind::LocalStats: return specs(local,"local_stats");
    case TelemetryKind::Health: return specs(health,"health");
    default: return {};
    }
}
const Spec *find_spec(Specs s, unsigned number) {
    for (std::size_t i = 0; i < s.count; ++i) if (s.spec[i].field == number) return s.spec + i;
    return nullptr;
}
DecodeError numeric(const Field &f, Encoding e, double &v) {
    const unsigned expected = (e == Encoding::Float || e == Encoding::Fixed || e == Encoding::SFixed) ? 5 : 0;
    if (f.wire != expected) return DecodeError::WrongWireType;
    if (e == Encoding::Float) {
        const auto bits = std::uint32_t(f.integer);
        float value = 0;
        static_assert(sizeof(value) == sizeof(bits), "IEEE binary32 required");
        std::memcpy(&value, &bits, sizeof(value));
        if (!std::isfinite(value)) return DecodeError::NonFinite;
        v = value;
        return DecodeError::None;
    }
    if (e == Encoding::Int) {
        if (f.integer > 0xffffffffULL && f.integer < 0xffffffff80000000ULL)
            return DecodeError::ValueOutOfRange;
        v = signed32(std::uint32_t(f.integer));
        return DecodeError::None;
    }
    if (f.integer > 0xffffffffULL) return DecodeError::ValueOutOfRange;
    const auto u = std::uint32_t(f.integer);
    if (e == Encoding::SFixed) v = signed32(u);
    else if (e == Encoding::Zigzag) v = (u & 1) ? -double(std::uint64_t(u / 2) + 1) : double(u / 2);
    else v = double(u);
    return DecodeError::None;
}
DecodeError decode_values(const std::uint8_t *p, std::size_t n, unsigned depth,
                          Specs s, FieldValues &out, bool repeated_temperature = false) {
    Reader r(p,n,depth);
    Field f;
    while (r.next(f)) {
        const Spec *desc = find_spec(s,f.number);
        if (desc == nullptr) continue;
        // Legacy repeated one_wire_temperature: retain last sample; new channel
        // fields 32..39 retain all eight explicitly named channel values.
        if (repeated_temperature && f.number == 23 && f.wire == 2) {
            if (f.length % 4 != 0) return DecodeError::Truncated;
            for (std::size_t i = 0; i < f.length; i += 4) {
                Field packed;
                packed.wire = 5;
                packed.integer = le32(f.bytes + i);
                double value = 0;
                const auto e = numeric(packed,Encoding::Float,value);
                if (e != DecodeError::None) return e;
                out.set(23,value);
            }
            continue;
        }
        double value = 0;
        const auto e = numeric(f,desc->encoding,value);
        if (e != DecodeError::None) return e;
        out.set(f.number,value);
    }
    return r.error;
}
bool valid_utf8(const std::uint8_t *p, std::size_t n) {
    std::size_t i = 0;
    while (i < n) {
        const unsigned c = p[i++];
        if (c == 0 || c < 0x20 || c == 0x7f) return false;
        if (c < 0x80) continue;
        unsigned extra = 0, minimum = 0, code = 0;
        if (c >= 0xc2 && c <= 0xdf) { extra = 1; minimum = 0x80; code = c & 0x1f; }
        else if (c >= 0xe0 && c <= 0xef) { extra = 2; minimum = 0x800; code = c & 0x0f; }
        else if (c >= 0xf0 && c <= 0xf4) { extra = 3; minimum = 0x10000; code = c & 7; }
        else return false;
        if (extra > n - i) return false;
        for (unsigned j = 0; j < extra; ++j) {
            const unsigned next = p[i++];
            if ((next & 0xc0) != 0x80) return false;
            code = (code << 6) | (next & 0x3f);
        }
        if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) return false;
    }
    return true;
}
template<std::size_t N> DecodeError copy_string(const Field &f, char (&out)[N]) {
    if (f.wire != 2) return DecodeError::WrongWireType;
    if (f.length >= N) return DecodeError::StringTooLong;
    if (!valid_utf8(f.bytes,f.length)) return DecodeError::InvalidString;
    std::memcpy(out,f.bytes,f.length);
    out[f.length] = '\0';
    return DecodeError::None;
}
DecodeError decode_nodeinfo(const std::uint8_t *p, std::size_t n, NodeInfo &out) {
    Reader r(p,n,1);
    Field f;
    while (r.next(f)) {
        DecodeError e = DecodeError::None;
        if (f.number == 1) e = copy_string(f,out.id);
        else if (f.number == 2) e = copy_string(f,out.long_name);
        else if (f.number == 3) e = copy_string(f,out.short_name);
        else if (f.number == 4 || f.number == 8) {
            if (f.wire != 2) return DecodeError::WrongWireType;
            continue; // Never retain MAC/public key bytes or turn them into labels.
        } else if (f.number == 5 || f.number == 6 || f.number == 7 || f.number == 9) {
            double value = 0;
            e = numeric(f,Encoding::UInt,value);
            if (e != DecodeError::None) return e;
            if ((f.number == 6 || f.number == 9) && value > 1) return DecodeError::ValueOutOfRange;
            if (f.number == 5) out.hw_model = std::uint32_t(value);
            else if (f.number == 7) out.role = std::uint32_t(value);
            else if (f.number == 6) out.is_licensed = value != 0;
            else out.is_unmessagable = value != 0;
        } else continue;
        if (e != DecodeError::None) return e;
        out.present |= std::uint16_t(1U << f.number);
    }
    return r.error;
}
DecodeError decode_telemetry(const std::uint8_t *p, std::size_t n, DecodedData &out) {
    Reader r(p,n,1);
    Field f;
    while (r.next(f)) {
        if (f.number == 1) {
            if (f.wire != 5) return DecodeError::WrongWireType;
            out.telemetry_time = std::uint32_t(f.integer);
            out.has_telemetry_time = true;
        } else if (f.number >= 2 && f.number <= 7) {
            if (f.wire != 2) return DecodeError::WrongWireType;
            out.telemetry_kind = static_cast<TelemetryKind>(f.number - 1);
            out.fields = FieldValues{}; // Protobuf oneof: last recognized member wins.
            const auto e = decode_values(f.bytes,f.length,2,telemetry_specs(out.telemetry_kind),
                                         out.fields,out.telemetry_kind == TelemetryKind::Environment);
            if (e != DecodeError::None) return e;
        }
    }
    return r.error;
}
void increment(std::uint64_t &v) {
    if (v != std::numeric_limits<std::uint64_t>::max()) ++v;
}
} // namespace

bool parse_lora_header(const std::uint8_t *p, std::size_t n, LoRaHeader &out) {
    out = LoRaHeader{};
    if (p == nullptr || n < LORA_HEADER_SIZE || n > MAX_LORA_PACKET) return false;
    out.to = le32(p);
    out.from = le32(p + 4);
    out.packet_id = le32(p + 8);
    out.flags = p[12];
    out.hop_limit = p[12] & 7;
    out.want_ack = (p[12] & 8) != 0;
    out.via_mqtt = (p[12] & 16) != 0;
    out.hop_start = p[12] >> 5;
    out.channel_hash = p[13];
    out.next_hop = p[14];
    out.relay_node = p[15];
    return true;
}
void build_meshtastic_nonce(std::uint64_t id, std::uint32_t from, std::uint8_t (&nonce)[16]) {
    for (unsigned i = 0; i < 8; ++i) nonce[i] = std::uint8_t(id >> (8 * i));
    for (unsigned i = 0; i < 4; ++i) nonce[8 + i] = std::uint8_t(from >> (8 * i));
    for (unsigned i = 12; i < 16; ++i) nonce[i] = 0;
}
bool expand_psk(const std::uint8_t *p, std::size_t n, std::uint8_t (&key)[32], std::size_t &key_len) {
    constexpr std::uint8_t default_key[16] = {
        0xd4,0xf1,0xbb,0x3a,0x20,0x29,0x07,0x59,0xf0,0xbc,0xff,0xab,0xcf,0x4e,0x69,0x01
    };
    std::memset(key,0,sizeof(key));
    key_len = 0;
    if (p == nullptr) return false;
    if (n == 1 && p[0] == 1) { std::memcpy(key,default_key,16); key_len = 16; return true; }
    if (n != 16 && n != 32) return false;
    std::memcpy(key,p,n);
    key_len = n;
    return true;
}
const char *decode_error_name(DecodeError e) {
    static constexpr const char *names[] = {
        "none","invalid_length","truncated","varint_overflow","invalid_tag","invalid_wire_type",
        "wrong_wire_type","value_out_of_range","invalid_port","missing_payload","string_too_long",
        "invalid_string","non_finite","depth_exceeded","header","decrypt","radio","channel"
    };
    static_assert(sizeof(names)/sizeof(names[0]) == static_cast<std::size_t>(DecodeError::Count), "error names");
    const auto i = static_cast<std::size_t>(e);
    return i < static_cast<std::size_t>(DecodeError::Count) ? names[i] : "unknown";
}
bool FieldValues::has(unsigned f) const { return f < MAX_FIELDS && (present & (std::uint64_t(1) << f)) != 0; }
void FieldValues::set(unsigned f, double v) {
    if (f >= MAX_FIELDS) return;
    value[f] = v;
    present |= std::uint64_t(1) << f;
}
void FieldValues::merge(const FieldValues &other) {
    for (unsigned f = 0; f < MAX_FIELDS; ++f) if (other.has(f)) set(f,other.value[f]);
}
DecodeError decode_meshtastic_data(const std::uint8_t *p, std::size_t n, DecodedData &out) {
    out = DecodedData{};
    if (p == nullptr || n == 0 || n > MAX_DATA_SIZE) return DecodeError::InvalidLength;
    DecodedData decoded;
    Reader r(p,n,0);
    Field f;
    const std::uint8_t *payload = nullptr;
    std::size_t payload_size = 0;
    while (r.next(f)) {
        if (f.number == 1) {
            double value = 0;
            const auto e = numeric(f,Encoding::UInt,value);
            if (e != DecodeError::None) return e;
            if (value > 0x7fffffffU) return DecodeError::ValueOutOfRange;
            decoded.portnum = std::uint32_t(value);
        } else if (f.number == 2) {
            if (f.wire != 2) return DecodeError::WrongWireType;
            payload = f.bytes;
            payload_size = f.length;
        } else if (f.number == 3) {
            if (f.wire != 0) return DecodeError::WrongWireType;
            if (f.integer > 1) return DecodeError::ValueOutOfRange;
        } else if (f.number >= 4 && f.number <= 8) {
            if (f.wire != 5) return DecodeError::WrongWireType;
        } else if (f.number == 9) {
            double value = 0;
            const auto e = numeric(f,Encoding::UInt,value);
            if (e != DecodeError::None) return e;
        } else if (f.number == 10 && f.wire != 2) return DecodeError::WrongWireType;
    }
    if (r.error != DecodeError::None) return r.error;
    if (decoded.portnum == 0) return DecodeError::InvalidPort;
    if (payload == nullptr) return DecodeError::MissingPayload;
    DecodeError e = DecodeError::None;
    switch (decoded.portnum) {
    case 67:
        decoded.kind = PacketKind::Telemetry;
        e = decode_telemetry(payload,payload_size,decoded);
        break;
    case 3:
        decoded.kind = PacketKind::Position;
        e = decode_values(payload,payload_size,1,specs(position,"position"),decoded.fields);
        if (e == DecodeError::None &&
            ((decoded.fields.has(1) && std::fabs(decoded.fields.value[1]) > 900000000) ||
             (decoded.fields.has(2) && std::fabs(decoded.fields.value[2]) > 1800000000) ||
             (decoded.fields.has(23) && decoded.fields.value[23] > 32))) e = DecodeError::ValueOutOfRange;
        break;
    case 4:
        decoded.kind = PacketKind::NodeInfo;
        e = decode_nodeinfo(payload,payload_size,decoded.node_info);
        break;
    default: break; // Unsupported payload bytes are opaque, not protobuf.
    }
    if (e == DecodeError::None) out = decoded;
    return e;
}
bool NodeStore::set_allowlist(const std::uint32_t *ids, std::size_t count) {
    nodes_ = {};
    allowlist_ = {};
    allowlist_size_ = 0;
    allowlist_valid_ = count <= MAX_TRACKED_NODES && (count == 0 || ids != nullptr);
    if (!allowlist_valid_) return false;
    for (std::size_t i = 0; i < count; ++i) allowlist_[i] = ids[i];
    allowlist_size_ = count;
    return true;
}
void NodeStore::record_rx() { increment(stats_.rx_packets); }
void NodeStore::record_error(DecodeError error) {
    const auto i = static_cast<std::size_t>(error);
    if (error != DecodeError::None && i < stats_.errors.size()) increment(stats_.errors[i]);
}
bool NodeStore::observe(const LoRaHeader &h, const DecodedData &d, double rssi, double snr, std::uint64_t seen) {
    increment(stats_.decode_success);
    if (d.kind == PacketKind::Unsupported) {
        for (auto &entry : stats_.unsupported) {
            if (entry.packets == 0 || entry.portnum == d.portnum) {
                entry.portnum = d.portnum;
                increment(entry.packets);
                return false;
            }
        }
        increment(stats_.unsupported_other);
        return false;
    }
    bool allowed = allowlist_valid_ && allowlist_size_ == 0;
    if (allowlist_valid_) {
        for (std::size_t i = 0; i < allowlist_size_; ++i) if (h.from == allowlist_[i]) allowed = true;
    }
    if (!allowed || !std::isfinite(rssi) || !std::isfinite(snr)) { increment(stats_.nodes_dropped); return false; }
    NodeRecord *target = nullptr;
    for (auto &node : nodes_) if (node.used && node.node_id == h.from) { target = &node; break; }
    if (target == nullptr) {
        for (auto &node : nodes_) if (!node.used) { target = &node; break; }
    }
    // No eviction: an RF sender cannot cause unlimited label churn.
    if (target == nullptr) { increment(stats_.nodes_dropped); return false; }
    target->used = true;
    target->node_id = h.from;
    target->header = h;
    target->rssi = rssi;
    target->snr = snr;
    target->last_seen = seen;
    increment(target->packets);
    if (d.kind == PacketKind::Telemetry) {
        const auto k = static_cast<std::size_t>(d.telemetry_kind);
        if (k > 0 && k < target->telemetry.size()) target->telemetry[k].merge(d.fields);
    } else if (d.kind == PacketKind::Position) target->position.merge(d.fields);
    else if (d.kind == PacketKind::NodeInfo) { target->node_info = d.node_info; target->has_node_info = true; }
    return true;
}
std::size_t NodeStore::size() const {
    std::size_t count = 0;
    for (const auto &node : nodes_) if (node.used) ++count;
    return count;
}

namespace {
// Every scrape uses bounded scratch space; no string/vector/iostream allocation.
class Writer {
public:
    Writer(MetricSink sink, void *context) : sink_(sink), context_(context) {}
    bool line(const char *format, ...) {
        if (!ok) return false;
        char line_buffer[768];
        va_list args;
        va_start(args,format);
        const int n = std::vsnprintf(line_buffer,sizeof(line_buffer),format,args);
        va_end(args);
        ok = n >= 0 && std::size_t(n) < sizeof(line_buffer) && sink_ != nullptr;
        if (ok) ok = sink_(line_buffer,std::size_t(n),context_);
        return ok;
    }
    bool ok = true;
private:
    MetricSink sink_;
    void *context_;
};
bool escape_label(const char *in, char *out, std::size_t capacity) {
    if (in == nullptr || capacity == 0) return false;
    std::size_t j = 0;
    // Also bounds work for accidentally unterminated configuration strings.
    for (std::size_t i = 0; i < 96; ++i) {
        const char c = in[i];
        if (c == '\0') { out[j] = '\0'; return true; }
        if (c == '\n' || c == '\\' || c == '"') {
            if (j + 2 >= capacity) return false;
            out[j++] = '\\';
            out[j++] = c == '\n' ? 'n' : c;
        } else {
            if (static_cast<unsigned char>(c) < 0x20 || j + 1 >= capacity) return false;
            out[j++] = c;
        }
    }
    return false;
}
void emit_values(Writer &w, const FieldValues &values, Specs s, const char *labels) {
    for (std::size_t i = 0; i < s.count && w.ok; ++i) {
        const Spec &desc = s.spec[i];
        if (!values.has(desc.field)) continue;
        double value = values.value[desc.field];
        if (!std::isfinite(value)) { w.ok = false; return; }
        if (s.spec == position) {
            if (desc.field == 1 || desc.field == 2) value *= 1e-7;
            if (desc.field == 11 || desc.field == 12 || desc.field == 13) value *= 0.01;
            if (desc.field == 16) value *= 1e-5;
        }
        w.line("meshtastic_x1_%s_%s{%s} %.9g\n",s.prefix,desc.name,labels,value);
    }
}
struct BufferContext { char *buffer; std::size_t capacity; std::size_t written; };
bool buffer_sink(const char *text, std::size_t n, void *context) {
    auto &b = *static_cast<BufferContext *>(context);
    if (n >= b.capacity - b.written) return false;
    std::memcpy(b.buffer + b.written,text,n);
    b.written += n;
    b.buffer[b.written] = '\0';
    return true;
}
} // namespace
bool format_x1_metrics(const NodeStore &store, const FormatOptions &options, MetricSink sink, void *context) {
    char gateway[192];
    if (!escape_label(options.gateway_id,gateway,sizeof(gateway)) || sink == nullptr) return false;
    char base[256];
    const int n = std::snprintf(base,sizeof(base),"ingest_path=\"esp32_lora\",gateway_id=\"%s\"",gateway);
    if (n < 0 || std::size_t(n) >= sizeof(base)) return false;
    Writer w(sink,context);
    const auto &stats = store.stats();
    w.line("# TYPE x1_lora_exporter_radio_ready gauge\nx1_lora_exporter_radio_ready{%s} %u\n",base,stats.radio_ready ? 1U : 0U);
    w.line("# TYPE x1_lora_exporter_rx_packets_total counter\nx1_lora_exporter_rx_packets_total{%s} %llu\n",base,static_cast<unsigned long long>(stats.rx_packets));
    w.line("# TYPE x1_lora_exporter_protobuf_decode_success_total counter\nx1_lora_exporter_protobuf_decode_success_total{%s} %llu\n",base,static_cast<unsigned long long>(stats.decode_success));
    w.line("# TYPE x1_lora_exporter_protobuf_decode_errors_total counter\n");
    for (std::size_t i = 1; i < stats.errors.size(); ++i)
        w.line("x1_lora_exporter_protobuf_decode_errors_total{%s,reason=\"%s\"} %llu\n",base,decode_error_name(static_cast<DecodeError>(i)),static_cast<unsigned long long>(stats.errors[i]));
    w.line("# TYPE x1_lora_exporter_unsupported_packets_total counter\n");
    for (const auto &entry : stats.unsupported) if (entry.packets != 0)
        w.line("x1_lora_exporter_unsupported_packets_total{%s,portnum=\"%lu\"} %llu\n",base,static_cast<unsigned long>(entry.portnum),static_cast<unsigned long long>(entry.packets));
    w.line("x1_lora_exporter_unsupported_packets_total{%s,portnum=\"other\"} %llu\n",base,static_cast<unsigned long long>(stats.unsupported_other));
    w.line("# TYPE x1_lora_exporter_uptime_seconds gauge\nx1_lora_exporter_uptime_seconds{%s} %llu\n",base,static_cast<unsigned long long>(options.uptime_seconds));
    w.line("# TYPE x1_lora_exporter_nodes_dropped_total counter\nx1_lora_exporter_nodes_dropped_total{%s} %llu\n",base,static_cast<unsigned long long>(stats.nodes_dropped));
    w.line("# TYPE meshtastic_x1_packets_total counter\n");
    for (const auto &node : store.nodes()) {
        if (!node.used || !w.ok) continue;
        char labels[320];
        const int count = std::snprintf(labels,sizeof(labels),"node_id=\"!%08lx\",%s",static_cast<unsigned long>(node.node_id),base);
        if (count < 0 || std::size_t(count) >= sizeof(labels)) return false;
        w.line("meshtastic_x1_rx_rssi_dbm{%s} %.9g\n",labels,node.rssi);
        w.line("meshtastic_x1_rx_snr_db{%s} %.9g\n",labels,node.snr);
        w.line("meshtastic_x1_hop_start{%s} %u\n",labels,unsigned(node.header.hop_start));
        w.line("meshtastic_x1_hop_limit{%s} %u\n",labels,unsigned(node.header.hop_limit));
        w.line("meshtastic_x1_last_packet_id{%s} %lu\n",labels,static_cast<unsigned long>(node.header.packet_id));
        w.line("meshtastic_x1_last_seen_timestamp_seconds{%s} %llu\n",labels,static_cast<unsigned long long>(node.last_seen));
        w.line("meshtastic_x1_packets_total{%s} %llu\n",labels,static_cast<unsigned long long>(node.packets));
        for (std::size_t k = 1; k < node.telemetry.size(); ++k)
            emit_values(w,node.telemetry[k],telemetry_specs(static_cast<TelemetryKind>(k)),labels);
        if (options.export_position) emit_values(w,node.position,specs(position,"position"),labels);
        if (node.has_node_info) {
            const auto &info = node.node_info;
            if ((info.present & (1U << 5)) != 0) w.line("meshtastic_x1_nodeinfo_hardware_model{%s} %lu\n",labels,static_cast<unsigned long>(info.hw_model));
            if ((info.present & (1U << 7)) != 0) w.line("meshtastic_x1_nodeinfo_role{%s} %lu\n",labels,static_cast<unsigned long>(info.role));
            if ((info.present & (1U << 6)) != 0) w.line("meshtastic_x1_nodeinfo_is_licensed{%s} %u\n",labels,info.is_licensed ? 1U : 0U);
            if ((info.present & (1U << 9)) != 0) w.line("meshtastic_x1_nodeinfo_is_unmessagable{%s} %u\n",labels,info.is_unmessagable ? 1U : 0U);
        }
    }
    return w.ok;
}
bool format_x1_metrics(const NodeStore &store, const FormatOptions &options,
                       char *buffer, std::size_t capacity, std::size_t &written) {
    written = 0;
    if (buffer == nullptr || capacity == 0) return false;
    buffer[0] = '\0';
    BufferContext b{buffer,capacity,0};
    const bool ok = format_x1_metrics(store,options,buffer_sink,&b);
    written = b.written;
    return ok;
}
} // namespace x1
