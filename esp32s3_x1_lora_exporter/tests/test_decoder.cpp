// Native host tests for meshtastic_lora_decoder.{h,cpp}.
// g++ -std=c++17 -Wall -Wextra -Werror meshtastic_lora_decoder.cpp test_decoder.cpp -o <exe>
#include "meshtastic_lora_decoder.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

using namespace x1;
using Bytes = std::vector<std::uint8_t>;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failures;                                                        \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                        \
    } while (0)
#define CHECK_ERR(expr, want) CHECK((expr) == (want))

// ---- protobuf encoding helpers -------------------------------------------
static void put_varint(Bytes &b, std::uint64_t v) {
    while (v >= 0x80) { b.push_back(std::uint8_t(v | 0x80)); v >>= 7; }
    b.push_back(std::uint8_t(v));
}
static void put_tag(Bytes &b, unsigned field, unsigned wire) { put_varint(b, (std::uint64_t(field) << 3) | wire); }
static void put_uint(Bytes &b, unsigned field, std::uint64_t v) { put_tag(b, field, 0); put_varint(b, v); }
static void put_int32(Bytes &b, unsigned field, std::int32_t v) {
    put_tag(b, field, 0);
    put_varint(b, std::uint64_t(std::int64_t(v))); // sign-extended like protobuf int32
}
static void put_fixed32(Bytes &b, unsigned field, std::uint32_t v) {
    put_tag(b, field, 5);
    for (int i = 0; i < 4; ++i) b.push_back(std::uint8_t(v >> (8 * i)));
}
static std::uint32_t float_bits(float f) { std::uint32_t u; std::memcpy(&u, &f, 4); return u; }
static void put_float(Bytes &b, unsigned field, float f) { put_fixed32(b, field, float_bits(f)); }
static void put_bytes(Bytes &b, unsigned field, const Bytes &v) {
    put_tag(b, field, 2);
    put_varint(b, v.size());
    b.insert(b.end(), v.begin(), v.end());
}
static void put_string(Bytes &b, unsigned field, const std::string &s) {
    put_bytes(b, field, Bytes(s.begin(), s.end()));
}
static Bytes data_msg(std::uint32_t port, const Bytes &payload) {
    Bytes b;
    put_uint(b, 1, port);
    put_bytes(b, 2, payload);
    return b;
}
static Bytes telemetry_msg(unsigned oneof_field, const Bytes &inner, bool with_time = true) {
    Bytes b;
    if (with_time) put_fixed32(b, 1, 1700000123U);
    put_bytes(b, oneof_field, inner);
    return b;
}
static DecodeError decode(const Bytes &b, DecodedData &out) {
    return decode_meshtastic_data(b.data(), b.size(), out);
}
static DecodeError decode_telemetry_inner(unsigned oneof, const Bytes &inner, DecodedData &out) {
    return decode(data_msg(67, telemetry_msg(oneof, inner)), out);
}
static bool near(double a, double b) { return std::fabs(a - b) < 1e-4; }
static bool contains(const std::string &s, const std::string &needle) { return s.find(needle) != std::string::npos; }

static LoRaHeader make_header(std::uint32_t from, std::uint32_t id = 0x1001, std::uint8_t flags = 0x73) {
    LoRaHeader h;
    std::uint8_t raw[16] = {};
    for (int i = 0; i < 4; ++i) raw[4 + i] = std::uint8_t(from >> (8 * i));
    for (int i = 0; i < 4; ++i) raw[8 + i] = std::uint8_t(id >> (8 * i));
    raw[12] = flags;
    raw[13] = 0x08;
    parse_lora_header(raw, sizeof(raw), h);
    return h;
}
static std::string render(const NodeStore &s, bool position = false, const char *gw = "gw",
                          std::uint64_t uptime = 42) {
    FormatOptions o;
    o.gateway_id = gw;
    o.export_position = position;
    o.uptime_seconds = uptime;
    std::vector<char> buf(1 << 17);
    std::size_t written = 0;
    const bool ok = format_x1_metrics(s, o, buf.data(), buf.size(), written);
    CHECK(ok);
    CHECK(written == std::strlen(buf.data()));
    return std::string(buf.data(), written);
}
static std::string line_prefix(std::uint32_t node, const char *name) {
    char b[160];
    std::snprintf(b, sizeof(b), "%s{node_id=\"!%08lx\",ingest_path=\"esp32_lora\",gateway_id=\"gw\"} ",
                  name, static_cast<unsigned long>(node));
    return b;
}
static bool has_metric(const std::string &out, std::uint32_t node, const char *name, const char *value) {
    return contains(out, line_prefix(node, name) + value + "\n");
}
static bool no_metric(const std::string &out, const char *name) { return !contains(out, std::string(name) + "{"); }

// ---- tests ---------------------------------------------------------------
static void test_header() {
    std::uint8_t raw[16] = {0x78, 0x56, 0x34, 0x12, 0xDD, 0xCC, 0xBB, 0xAA,
                            0x01, 0x02, 0x03, 0x04, 0x73, 0x08, 0x55, 0x66};
    LoRaHeader h;
    CHECK(parse_lora_header(raw, 16, h));
    CHECK(h.to == 0x12345678U && h.from == 0xAABBCCDDU && h.packet_id == 0x04030201U);
    CHECK(h.flags == 0x73 && h.hop_limit == 3 && h.hop_start == 3);
    CHECK(!h.want_ack && h.via_mqtt);
    CHECK(h.channel_hash == 0x08 && h.next_hop == 0x55 && h.relay_node == 0x66);
    raw[12] = 0xE8; // hop_start 7, hop_limit 0, want_ack
    CHECK(parse_lora_header(raw, 16, h));
    CHECK(h.hop_start == 7 && h.hop_limit == 0 && h.want_ack && !h.via_mqtt);
    CHECK(parse_lora_header(raw, 16, h));
    std::uint8_t big[255] = {};
    CHECK(parse_lora_header(big, 255, h)); // max packet accepted
    CHECK(!parse_lora_header(raw, 15, h));
    CHECK(h.from == 0 && h.packet_id == 0); // reset on failure
    CHECK(!parse_lora_header(raw, 0, h));
    CHECK(!parse_lora_header(nullptr, 16, h));
    std::uint8_t huge[256] = {};
    CHECK(!parse_lora_header(huge, 256, h));
}

static void test_nonce_and_psk() {
    std::uint8_t nonce[16];
    std::memset(nonce, 0xEE, sizeof(nonce));
    build_meshtastic_nonce(0x1122334455667788ULL, 0xAABBCCDDU, nonce);
    const std::uint8_t expect[16] = {0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11,
                                     0xDD, 0xCC, 0xBB, 0xAA, 0, 0, 0, 0};
    CHECK(sizeof(nonce) == 16);
    CHECK(std::memcmp(nonce, expect, 16) == 0);

    std::uint8_t key[32];
    std::size_t len = 99;
    const std::uint8_t shorthand[1] = {1};
    CHECK(expand_psk(shorthand, 1, key, len));
    CHECK(len == 16 && key[0] == 0xd4 && key[15] == 0x01);
    for (std::size_t i = 16; i < 32; ++i) CHECK(key[i] == 0);

    std::uint8_t k16[16], k32[32];
    for (int i = 0; i < 32; ++i) { k32[i] = std::uint8_t(i + 1); if (i < 16) k16[i] = std::uint8_t(0xA0 + i); }
    CHECK(expand_psk(k16, 16, key, len) && len == 16 && std::memcmp(key, k16, 16) == 0);
    CHECK(expand_psk(k32, 32, key, len) && len == 32 && std::memcmp(key, k32, 32) == 0);

    const std::uint8_t other_short[1] = {2}, zero[1] = {0};
    const std::uint8_t *bad[] = {other_short, zero, k16, k16, k32, k32};
    const std::size_t bad_len[] = {1, 1, 0, 15, 17, 31};
    for (std::size_t i = 0; i < 6; ++i) {
        std::memset(key, 0x55, sizeof(key));
        len = 7;
        CHECK(!expand_psk(bad[i], bad_len[i], key, len));
        CHECK(len == 0);
        bool zeroed = true;
        for (auto c : key) zeroed = zeroed && c == 0;
        CHECK(zeroed);
    }
    CHECK(!expand_psk(nullptr, 16, key, len) && len == 0);
    CHECK(!expand_psk(k32, 33, key, len));
}

static void test_telemetry() {
    DecodedData d;
    // Device
    Bytes dev;
    put_uint(dev, 1, 87); put_float(dev, 2, 4.0f); put_float(dev, 3, 12.5f);
    put_float(dev, 4, 1.25f); put_uint(dev, 5, 123456);
    CHECK_ERR(decode_telemetry_inner(2, dev, d), DecodeError::None);
    CHECK(d.portnum == 67 && d.kind == PacketKind::Telemetry && d.telemetry_kind == TelemetryKind::Device);
    CHECK(d.has_telemetry_time && d.telemetry_time == 1700000123U);
    CHECK(d.fields.has(1) && d.fields.value[1] == 87);
    CHECK(near(d.fields.value[2], 4.0) && near(d.fields.value[3], 12.5));
    CHECK(near(d.fields.value[4], 1.25) && d.fields.value[5] == 123456);
    CHECK(!d.fields.has(6));

    // Explicit zero is distinct from absent.
    Bytes zero;
    put_uint(zero, 1, 0);
    CHECK_ERR(decode_telemetry_inner(2, zero, d), DecodeError::None);
    CHECK(d.fields.has(1) && d.fields.value[1] == 0 && !d.fields.has(2));

    // Environment, including legacy packed one_wire_temperature (last wins)
    Bytes env;
    put_float(env, 1, 21.5f); put_float(env, 2, 55.0f); put_float(env, 3, 1013.25f);
    put_uint(env, 7, 50);
    Bytes packed;
    for (float f : {10.0f, 11.0f, 12.5f}) for (int i = 0; i < 4; ++i) packed.push_back(std::uint8_t(float_bits(f) >> (8 * i)));
    put_bytes(env, 23, packed);
    put_float(env, 32, 7.5f);
    CHECK_ERR(decode_telemetry_inner(3, env, d), DecodeError::None);
    CHECK(d.telemetry_kind == TelemetryKind::Environment);
    CHECK(near(d.fields.value[1], 21.5) && near(d.fields.value[2], 55.0) && near(d.fields.value[3], 1013.25));
    CHECK(d.fields.value[7] == 50 && near(d.fields.value[23], 12.5) && near(d.fields.value[32], 7.5));
    Bytes badpacked;
    put_bytes(badpacked, 23, Bytes{1, 2, 3});
    CHECK_ERR(decode_telemetry_inner(3, badpacked, d), DecodeError::Truncated);

    // Air quality
    Bytes air;
    put_uint(air, 1, 3); put_uint(air, 2, 8); put_uint(air, 13, 415); put_float(air, 14, 22.0f);
    CHECK_ERR(decode_telemetry_inner(4, air, d), DecodeError::None);
    CHECK(d.telemetry_kind == TelemetryKind::AirQuality && d.fields.value[2] == 8 && d.fields.value[13] == 415);
    CHECK(near(d.fields.value[14], 22.0));

    // Power
    Bytes pw;
    put_float(pw, 1, 5.1f); put_float(pw, 2, 250.0f); put_float(pw, 15, 3.3f);
    CHECK_ERR(decode_telemetry_inner(5, pw, d), DecodeError::None);
    CHECK(d.telemetry_kind == TelemetryKind::Power && near(d.fields.value[1], 5.1) && near(d.fields.value[2], 250.0));
    CHECK(near(d.fields.value[15], 3.3));

    // Local stats incl. negative int32 noise floor
    Bytes ls;
    put_uint(ls, 1, 99); put_float(ls, 2, 3.5f); put_uint(ls, 4, 10); put_uint(ls, 5, 20);
    put_uint(ls, 13, 55000); put_int32(ls, 15, -100);
    CHECK_ERR(decode_telemetry_inner(6, ls, d), DecodeError::None);
    CHECK(d.telemetry_kind == TelemetryKind::LocalStats && d.fields.value[1] == 99 && d.fields.value[5] == 20);
    CHECK(d.fields.value[13] == 55000 && d.fields.value[15] == -100);

    // Health
    Bytes hl;
    put_uint(hl, 1, 72); put_uint(hl, 2, 98); put_float(hl, 3, 36.5f);
    CHECK_ERR(decode_telemetry_inner(7, hl, d), DecodeError::None);
    CHECK(d.telemetry_kind == TelemetryKind::Health && d.fields.value[1] == 72 && d.fields.value[2] == 98);
    CHECK(near(d.fields.value[3], 36.5));

    // Oneof: last recognized member wins and replaces earlier values.
    Bytes both;
    put_bytes(both, 2, dev);
    put_bytes(both, 7, hl);
    CHECK_ERR(decode(data_msg(67, both), d), DecodeError::None);
    CHECK(d.telemetry_kind == TelemetryKind::Health && !d.fields.has(5));

    // Telemetry errors
    Bytes nan_dev;
    put_fixed32(nan_dev, 2, 0x7fc00000U);
    CHECK_ERR(decode_telemetry_inner(2, nan_dev, d), DecodeError::NonFinite);
    Bytes inf_dev;
    put_fixed32(inf_dev, 2, 0x7f800000U);
    CHECK_ERR(decode_telemetry_inner(2, inf_dev, d), DecodeError::NonFinite);
    Bytes wrong;
    put_uint(wrong, 2, 5); // voltage is a float, varint is wrong
    CHECK_ERR(decode_telemetry_inner(2, wrong, d), DecodeError::WrongWireType);
    Bytes huge;
    put_uint(huge, 1, 0x100000000ULL);
    CHECK_ERR(decode_telemetry_inner(2, huge, d), DecodeError::ValueOutOfRange);
    Bytes wrong_oneof;
    put_uint(wrong_oneof, 2, 1);
    CHECK_ERR(decode(data_msg(67, wrong_oneof), d), DecodeError::WrongWireType);
    Bytes bad_time;
    put_uint(bad_time, 1, 5);
    CHECK_ERR(decode(data_msg(67, bad_time), d), DecodeError::WrongWireType);
    // Unknown fields inside telemetry are skipped.
    Bytes unk = dev;
    put_uint(unk, 99, 7);
    CHECK_ERR(decode_telemetry_inner(2, unk, d), DecodeError::None);
}

static void test_position() {
    DecodedData d;
    Bytes pos;
    put_fixed32(pos, 1, 357000000U);              // sfixed32 latitude_i
    put_fixed32(pos, 2, 1397000000U);             // longitude_i
    put_int32(pos, 3, 40);                        // altitude
    put_fixed32(pos, 4, 1700000000U);             // time
    put_uint(pos, 19, 9);                         // sats_in_view
    put_uint(pos, 23, 13);                        // precision_bits
    CHECK_ERR(decode(data_msg(3, pos), d), DecodeError::None);
    CHECK(d.kind == PacketKind::Position && d.portnum == 3);
    CHECK(d.fields.value[1] == 357000000.0 && d.fields.value[2] == 1397000000.0);
    CHECK(d.fields.value[3] == 40 && d.fields.value[19] == 9 && d.fields.value[23] == 13);

    Bytes south;
    put_fixed32(south, 1, std::uint32_t(std::int32_t(-337000000)));
    put_fixed32(south, 2, std::uint32_t(std::int32_t(-1500000000)));
    CHECK_ERR(decode(data_msg(3, south), d), DecodeError::None);
    CHECK(d.fields.value[1] == -337000000.0 && d.fields.value[2] == -1500000000.0);

    Bytes zz;
    put_uint(zz, 9, 3); // zigzag -2
    CHECK_ERR(decode(data_msg(3, zz), d), DecodeError::None);
    CHECK(d.fields.value[9] == -2);

    Bytes badlat;
    put_fixed32(badlat, 1, 950000000U);
    CHECK_ERR(decode(data_msg(3, badlat), d), DecodeError::ValueOutOfRange);
    Bytes badlon;
    put_fixed32(badlon, 2, std::uint32_t(std::int32_t(-1900000000)));
    CHECK_ERR(decode(data_msg(3, badlon), d), DecodeError::ValueOutOfRange);
    Bytes badprec;
    put_uint(badprec, 23, 33);
    CHECK_ERR(decode(data_msg(3, badprec), d), DecodeError::ValueOutOfRange);
    Bytes wire;
    put_uint(wire, 1, 5); // latitude must be fixed32
    CHECK_ERR(decode(data_msg(3, wire), d), DecodeError::WrongWireType);
}

static void test_nodeinfo() {
    DecodedData d;
    Bytes ni;
    put_string(ni, 1, "!12345678");
    put_string(ni, 2, "Test Node \xE6\x97\xA5");
    put_string(ni, 3, "TN01");
    put_bytes(ni, 4, Bytes{1, 2, 3, 4, 5, 6});
    put_uint(ni, 5, 43);
    put_uint(ni, 6, 1);
    put_uint(ni, 7, 2);
    put_bytes(ni, 8, Bytes(32, 0xAA));
    put_uint(ni, 9, 0);
    CHECK_ERR(decode(data_msg(4, ni), d), DecodeError::None);
    CHECK(d.kind == PacketKind::NodeInfo);
    CHECK(std::strcmp(d.node_info.id, "!12345678") == 0);
    CHECK(std::strcmp(d.node_info.long_name, "Test Node \xE6\x97\xA5") == 0);
    CHECK(std::strcmp(d.node_info.short_name, "TN01") == 0);
    CHECK(d.node_info.hw_model == 43 && d.node_info.role == 2);
    CHECK(d.node_info.is_licensed && !d.node_info.is_unmessagable);
    CHECK((d.node_info.present & (1U << 5)) && (d.node_info.present & (1U << 6)));
    CHECK((d.node_info.present & (1U << 7)) && (d.node_info.present & (1U << 9)));
    CHECK(!(d.node_info.present & (1U << 4)) && !(d.node_info.present & (1U << 8)));

    Bytes longshort;
    put_string(longshort, 3, "ABCDEFGH"); // 8 chars: no room for NUL in char[8]
    CHECK_ERR(decode(data_msg(4, longshort), d), DecodeError::StringTooLong);
    Bytes badutf;
    put_bytes(badutf, 2, Bytes{0xC3, 0x28});
    CHECK_ERR(decode(data_msg(4, badutf), d), DecodeError::InvalidString);
    Bytes ctl;
    put_bytes(ctl, 2, Bytes{'a', 0x01});
    CHECK_ERR(decode(data_msg(4, ctl), d), DecodeError::InvalidString);
    Bytes surrogate;
    put_bytes(surrogate, 2, Bytes{0xED, 0xA0, 0x80});
    CHECK_ERR(decode(data_msg(4, surrogate), d), DecodeError::InvalidString);
    Bytes overlong;
    put_bytes(overlong, 2, Bytes{0xC0, 0x80});
    CHECK_ERR(decode(data_msg(4, overlong), d), DecodeError::InvalidString);
    Bytes badlic;
    put_uint(badlic, 6, 2);
    CHECK_ERR(decode(data_msg(4, badlic), d), DecodeError::ValueOutOfRange);
    Bytes badmac;
    put_uint(badmac, 4, 1);
    CHECK_ERR(decode(data_msg(4, badmac), d), DecodeError::WrongWireType);
    Bytes wrongstr;
    put_uint(wrongstr, 2, 1);
    CHECK_ERR(decode(data_msg(4, wrongstr), d), DecodeError::WrongWireType);
}

static void test_data_envelope_and_malformed() {
    DecodedData d;
    // portnum == 0 rejected
    Bytes p0;
    put_uint(p0, 1, 0);
    put_bytes(p0, 2, Bytes{1});
    CHECK_ERR(decode(p0, d), DecodeError::InvalidPort);
    Bytes noport;
    put_bytes(noport, 2, Bytes{1});
    CHECK_ERR(decode(noport, d), DecodeError::InvalidPort);
    Bytes nopayload;
    put_uint(nopayload, 1, 67);
    CHECK_ERR(decode(nopayload, d), DecodeError::MissingPayload);

    // Unsupported portnum is decodable, opaque, and marked Unsupported.
    Bytes text = data_msg(1, Bytes{'h', 'i', 0xFF, 0x00}); // not protobuf, not inspected
    CHECK_ERR(decode(text, d), DecodeError::None);
    CHECK(d.portnum == 1 && d.kind == PacketKind::Unsupported && d.fields.present == 0);
    CHECK_ERR(decode(data_msg(0x7fffffff, Bytes{}), d), DecodeError::None);
    Bytes portbig;
    put_uint(portbig, 1, 0x80000000ULL);
    put_bytes(portbig, 2, Bytes{});
    CHECK_ERR(decode(portbig, d), DecodeError::ValueOutOfRange);

    // Known Data fields are validated; extras are tolerated.
    Bytes extras = data_msg(67, telemetry_msg(2, Bytes{}));
    put_uint(extras, 3, 1);
    put_fixed32(extras, 4, 1);
    put_fixed32(extras, 7, 0x1234);
    put_uint(extras, 9, 5);
    put_bytes(extras, 10, Bytes{1});
    put_uint(extras, 77, 1);
    CHECK_ERR(decode(extras, d), DecodeError::None);
    Bytes want;
    put_uint(want, 3, 2);
    put_uint(want, 1, 1);
    put_bytes(want, 2, Bytes{});
    CHECK_ERR(decode(want, d), DecodeError::ValueOutOfRange);
    Bytes dwire;
    put_uint(dwire, 4, 1);
    put_uint(dwire, 1, 1);
    put_bytes(dwire, 2, Bytes{});
    CHECK_ERR(decode(dwire, d), DecodeError::WrongWireType);
    Bytes req10;
    put_uint(req10, 10, 1);
    CHECK_ERR(decode(req10, d), DecodeError::WrongWireType);
    Bytes payload_wire;
    put_uint(payload_wire, 2, 1);
    CHECK_ERR(decode(payload_wire, d), DecodeError::WrongWireType);
    Bytes port_wire;
    put_bytes(port_wire, 1, Bytes{1});
    CHECK_ERR(decode(port_wire, d), DecodeError::WrongWireType);

    // Length bounds
    CHECK_ERR(decode_meshtastic_data(nullptr, 4, d), DecodeError::InvalidLength);
    const std::uint8_t one = 0x08;
    CHECK_ERR(decode_meshtastic_data(&one, 0, d), DecodeError::InvalidLength);
    Bytes oversized(MAX_DATA_SIZE + 1, 0);
    CHECK_ERR(decode(oversized, d), DecodeError::InvalidLength);
    Bytes maxsize = data_msg(1, Bytes(MAX_DATA_SIZE - 5, 'x')); // 2 port bytes + 1 tag + 2 length bytes
    CHECK(maxsize.size() <= MAX_DATA_SIZE);
    CHECK_ERR(decode(maxsize, d), DecodeError::None);

    // Malformed varint / length / tags
    Bytes overflow{0x08};
    for (int i = 0; i < 9; ++i) overflow.push_back(0xFF);
    overflow.push_back(0x02); // 10th byte > 1
    CHECK_ERR(decode(overflow, d), DecodeError::VarintOverflow);
    Bytes endless{0x08};
    for (int i = 0; i < 12; ++i) endless.push_back(0x80);
    CHECK_ERR(decode(endless, d), DecodeError::VarintOverflow);
    Bytes max64{0x08};
    for (int i = 0; i < 9; ++i) max64.push_back(0xFF);
    max64.push_back(0x01); // valid 64-bit max, but out of range for portnum
    CHECK_ERR(decode(max64, d), DecodeError::ValueOutOfRange);
    CHECK_ERR(decode(Bytes{0x08, 0x80}, d), DecodeError::Truncated);          // truncated varint
    CHECK_ERR(decode(Bytes{0x80}, d), DecodeError::Truncated);                // truncated tag
    CHECK_ERR(decode(Bytes{0x12, 0x05, 'a'}, d), DecodeError::Truncated);     // length OOB
    CHECK_ERR(decode(Bytes{0x12}, d), DecodeError::Truncated);                // missing length
    CHECK_ERR(decode(Bytes{0x12, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F}, d), DecodeError::Truncated); // huge length
    CHECK_ERR(decode(Bytes{0x25, 0x00}, d), DecodeError::Truncated);          // fixed32 short
    CHECK_ERR(decode(Bytes{0x21, 1, 2, 3}, d), DecodeError::Truncated);       // fixed64 short
    CHECK_ERR(decode(Bytes{0x00}, d), DecodeError::InvalidTag);               // field 0
    CHECK_ERR(decode(Bytes{0x0B}, d), DecodeError::InvalidWireType);          // start group
    CHECK_ERR(decode(Bytes{0x0C}, d), DecodeError::InvalidWireType);          // end group
    CHECK_ERR(decode(Bytes{0x0E}, d), DecodeError::InvalidWireType);          // wire type 6
    CHECK_ERR(decode(Bytes{0x0F}, d), DecodeError::InvalidWireType);          // wire type 7
    CHECK_ERR(decode(Bytes{0xF8, 0xFF, 0xFF, 0xFF, 0x7F, 0x00}, d), DecodeError::InvalidTag); // field > 2^29-1
    // Nested payload length overrun
    CHECK_ERR(decode(data_msg(67, Bytes{0x12, 0x7F, 0x01}), d), DecodeError::Truncated);
    // Fixed64 unknown field is skippable
    Bytes fixed64 = data_msg(1, Bytes{});
    fixed64.push_back(0x59); // field 11 wire 1
    for (int i = 0; i < 8; ++i) fixed64.push_back(0);
    CHECK_ERR(decode(fixed64, d), DecodeError::None);

    // Transactional: output reset on error
    DecodedData dirty;
    dirty.portnum = 99;
    dirty.fields.set(3, 5);
    CHECK_ERR(decode(Bytes{0x0B}, dirty), DecodeError::InvalidWireType);
    CHECK(dirty.portnum == 0 && dirty.fields.present == 0 && dirty.kind == PacketKind::Unsupported);
}

static void test_fieldvalues() {
    FieldValues a, b;
    CHECK(!a.has(0) && !a.has(47) && !a.has(48) && !a.has(1000));
    a.set(5, 1.5);
    a.set(MAX_FIELDS, 9.0); // ignored
    a.set(1000, 9.0);       // ignored
    CHECK(a.has(5) && a.present == (std::uint64_t(1) << 5));
    b.set(5, 2.5);
    b.set(6, 0.0);
    a.merge(b);
    CHECK(a.value[5] == 2.5 && a.has(6) && a.value[6] == 0.0);
    FieldValues empty;
    a.merge(empty);
    CHECK(a.value[5] == 2.5);
}

static void test_error_names() {
    CHECK(std::strcmp(decode_error_name(DecodeError::None), "none") == 0);
    CHECK(std::strcmp(decode_error_name(DecodeError::Truncated), "truncated") == 0);
    CHECK(std::strcmp(decode_error_name(DecodeError::Channel), "channel") == 0);
    CHECK(std::strcmp(decode_error_name(DecodeError::Count), "unknown") == 0);
    for (std::size_t i = 0; i < std::size_t(DecodeError::Count); ++i)
        CHECK(std::strcmp(decode_error_name(DecodeError(i)), "unknown") != 0);
}

static DecodedData decoded_device(unsigned battery, float volts) {
    Bytes dev;
    put_uint(dev, 1, battery);
    put_float(dev, 2, volts);
    DecodedData d;
    CHECK(decode_telemetry_inner(2, dev, d) == DecodeError::None);
    return d;
}

static void test_node_store() {
    NodeStore s;
    // 16 distinct nodes accepted, 17th dropped; existing nodes still updated.
    for (std::uint32_t i = 0; i < MAX_TRACKED_NODES; ++i)
        CHECK(s.observe(make_header(0x100 + i), decoded_device(50 + i, 3.7f), -90.0, 5.0, 1000 + i));
    CHECK(s.size() == MAX_TRACKED_NODES);
    CHECK(!s.observe(make_header(0x999), decoded_device(1, 3.0f), -90, 5, 1));
    CHECK(s.size() == MAX_TRACKED_NODES && s.stats().nodes_dropped == 1);
    CHECK(s.observe(make_header(0x100), decoded_device(10, 3.2f), -80, 4, 2000));
    CHECK(s.size() == MAX_TRACKED_NODES && s.nodes()[0].packets == 2);
    CHECK(s.nodes()[0].rssi == -80 && s.nodes()[0].last_seen == 2000);
    CHECK(s.nodes()[0].telemetry[std::size_t(TelemetryKind::Device)].value[1] == 10);
    CHECK(s.stats().decode_success == MAX_TRACKED_NODES + 2);
    // Non-finite RF metadata is dropped.
    NodeStore f;
    CHECK(!f.observe(make_header(1), decoded_device(1, 1.0f), std::nan(""), 1, 0));
    CHECK(!f.observe(make_header(1), decoded_device(1, 1.0f), 1, std::numeric_limits<double>::infinity(), 0));
    CHECK(f.size() == 0 && f.stats().nodes_dropped == 2);

    // Allowlist
    NodeStore a;
    const std::uint32_t ids[] = {0x10, 0x20};
    CHECK(a.set_allowlist(ids, 2));
    CHECK(a.observe(make_header(0x10), decoded_device(1, 1.0f), -90, 1, 1));
    CHECK(a.observe(make_header(0x20), decoded_device(1, 1.0f), -90, 1, 1));
    CHECK(!a.observe(make_header(0x30), decoded_device(1, 1.0f), -90, 1, 1));
    CHECK(a.size() == 2 && a.stats().nodes_dropped == 1);
    CHECK(a.set_allowlist(nullptr, 0)); // empty = permit all; clears nodes
    CHECK(a.size() == 0 && a.stats().decode_success == 3); // lifetime counters kept
    CHECK(a.observe(make_header(0x30), decoded_device(1, 1.0f), -90, 1, 1));
    std::uint32_t too_many[MAX_TRACKED_NODES + 1] = {};
    CHECK(!a.set_allowlist(too_many, MAX_TRACKED_NODES + 1));
    CHECK(!a.observe(make_header(0), decoded_device(1, 1.0f), -90, 1, 1)); // fail closed
    CHECK(!a.set_allowlist(nullptr, 1));
    CHECK(!a.observe(make_header(0x10), decoded_device(1, 1.0f), -90, 1, 1));
    CHECK(a.set_allowlist(too_many, MAX_TRACKED_NODES)); // exactly 16 is valid
    CHECK(a.observe(make_header(0), decoded_device(1, 1.0f), -90, 1, 1));

    // Unsupported ports only count.
    NodeStore u;
    DecodedData text;
    CHECK(decode(data_msg(1, Bytes{'x'}), text) == DecodeError::None);
    CHECK(!u.observe(make_header(0x1), text, -90, 1, 1));
    CHECK(!u.observe(make_header(0x1), text, -90, 1, 1));
    CHECK(u.size() == 0 && u.stats().unsupported[0].portnum == 1 && u.stats().unsupported[0].packets == 2);
    for (std::uint32_t port = 100; port < 100 + MAX_UNSUPPORTED_PORTS + 3; ++port) {
        DecodedData o;
        CHECK(decode(data_msg(port, Bytes{}), o) == DecodeError::None);
        u.observe(make_header(0x1), o, -90, 1, 1);
    }
    CHECK(u.stats().unsupported_other == 4); // 1 + 15 slots filled, 4 overflow
    CHECK(u.stats().decode_success == 2 + MAX_UNSUPPORTED_PORTS + 3);

    // record_* counters; None is not an error; Count is ignored.
    NodeStore e;
    e.record_rx(); e.record_rx();
    e.record_error(DecodeError::Radio);
    e.record_error(DecodeError::None);
    e.record_error(DecodeError::Count);
    CHECK(e.stats().rx_packets == 2 && e.stats().errors[std::size_t(DecodeError::Radio)] == 1);
    CHECK(e.stats().errors[0] == 0);

    // Telemetry kinds merge per kind; position and nodeinfo retained.
    NodeStore m;
    Bytes hl; put_uint(hl, 1, 70);
    DecodedData health;
    CHECK(decode_telemetry_inner(7, hl, health) == DecodeError::None);
    Bytes hl2; put_uint(hl2, 2, 95);
    DecodedData health2;
    CHECK(decode_telemetry_inner(7, hl2, health2) == DecodeError::None);
    CHECK(m.observe(make_header(0x1), health, -90, 1, 1));
    CHECK(m.observe(make_header(0x1), health2, -90, 1, 2));
    const auto &h = m.nodes()[0].telemetry[std::size_t(TelemetryKind::Health)];
    CHECK(h.has(1) && h.has(2) && h.value[1] == 70 && h.value[2] == 95);
    DecodedData ni;
    Bytes info; put_string(info, 3, "AB");
    CHECK(decode(data_msg(4, info), ni) == DecodeError::None);
    CHECK(m.observe(make_header(0x1), ni, -90, 1, 3) && m.nodes()[0].has_node_info);
    CHECK(std::strcmp(m.nodes()[0].node_info.short_name, "AB") == 0);
}

static void test_format_metrics() {
    NodeStore s;
    const std::uint32_t id = 0x12345678;
    s.record_rx(); s.record_rx(); s.record_rx();
    s.stats().radio_ready = true;
    s.record_error(DecodeError::Channel);
    s.record_error(DecodeError::Decrypt);
    s.record_error(DecodeError::Decrypt);

    Bytes dev;
    put_uint(dev, 1, 87); put_float(dev, 2, 4.0f); put_uint(dev, 5, 3600);
    DecodedData d;
    CHECK(decode_telemetry_inner(2, dev, d) == DecodeError::None);
    CHECK(s.observe(make_header(id, 0xCAFE, 0x73), d, -97.5, 6.25, 1700000999));
    Bytes env; put_float(env, 1, 21.5f);
    CHECK(decode_telemetry_inner(3, env, d) == DecodeError::None);
    CHECK(s.observe(make_header(id, 0xCAFF, 0x73), d, -97.5, 6.25, 1700001000));
    Bytes air; put_uint(air, 2, 8);
    CHECK(decode_telemetry_inner(4, air, d) == DecodeError::None);
    s.observe(make_header(id), d, -97.5, 6.25, 1700001000);
    Bytes pw; put_float(pw, 1, 5.0f);
    CHECK(decode_telemetry_inner(5, pw, d) == DecodeError::None);
    s.observe(make_header(id), d, -97.5, 6.25, 1700001000);
    Bytes ls; put_int32(ls, 15, -100); put_uint(ls, 5, 20);
    CHECK(decode_telemetry_inner(6, ls, d) == DecodeError::None);
    s.observe(make_header(id), d, -97.5, 6.25, 1700001000);
    Bytes hl; put_uint(hl, 1, 72);
    CHECK(decode_telemetry_inner(7, hl, d) == DecodeError::None);
    s.observe(make_header(id), d, -97.5, 6.25, 1700001000);
    Bytes pos; put_fixed32(pos, 1, 357000000U); put_fixed32(pos, 2, 1397000000U); put_int32(pos, 3, 40);
    put_uint(pos, 12, 150);
    CHECK(decode(data_msg(3, pos), d) == DecodeError::None);
    s.observe(make_header(id), d, -97.5, 6.25, 1700001000);
    Bytes ni; put_string(ni, 3, "AB"); put_uint(ni, 5, 43); put_uint(ni, 6, 1); put_uint(ni, 7, 2); put_uint(ni, 9, 1);
    CHECK(decode(data_msg(4, ni), d) == DecodeError::None);
    s.observe(make_header(id), d, -97.5, 6.25, 1700001000);
    DecodedData text;
    CHECK(decode(data_msg(1, Bytes{'x'}), text) == DecodeError::None);
    s.observe(make_header(id), text, -97.5, 6.25, 1700001000);

    const std::string out = render(s, false, "gw", 42);

    // Every sample line is tagged ingest_path="esp32_lora"; no Sense series leak in.
    std::size_t start = 0, samples = 0;
    while (start < out.size()) {
        const std::size_t end = out.find('\n', start);
        CHECK(end != std::string::npos);
        const std::string line = out.substr(start, end - start);
        start = end + 1;
        if (line.empty() || line[0] == '#') continue;
        ++samples;
        CHECK(contains(line, "ingest_path=\"esp32_lora\""));
        CHECK(contains(line, "gateway_id=\"gw\""));
    }
    CHECK(samples > 20);
    CHECK(!contains(out, "xiao_sense_") && !contains(out, "esp32s3_"));

    // Exporter self metrics
    const std::string base = "{ingest_path=\"esp32_lora\",gateway_id=\"gw\"}";
    CHECK(contains(out, "# TYPE x1_lora_exporter_radio_ready gauge\n"));
    CHECK(contains(out, "x1_lora_exporter_radio_ready" + base + " 1\n"));
    CHECK(contains(out, "x1_lora_exporter_rx_packets_total" + base + " 3\n"));
    CHECK(contains(out, "x1_lora_exporter_protobuf_decode_success_total" + base + " 9\n"));
    CHECK(contains(out, "# TYPE x1_lora_exporter_protobuf_decode_errors_total counter\n"));
    CHECK(contains(out, "x1_lora_exporter_protobuf_decode_errors_total{ingest_path=\"esp32_lora\",gateway_id=\"gw\",reason=\"channel\"} 1\n"));
    CHECK(contains(out, "x1_lora_exporter_protobuf_decode_errors_total{ingest_path=\"esp32_lora\",gateway_id=\"gw\",reason=\"decrypt\"} 2\n"));
    CHECK(contains(out, "reason=\"truncated\"} 0\n"));
    CHECK(!contains(out, "reason=\"none\""));
    CHECK(contains(out, "# TYPE x1_lora_exporter_unsupported_packets_total counter\n"));
    CHECK(contains(out, "x1_lora_exporter_unsupported_packets_total{ingest_path=\"esp32_lora\",gateway_id=\"gw\",portnum=\"1\"} 1\n"));
    CHECK(contains(out, "x1_lora_exporter_unsupported_packets_total{ingest_path=\"esp32_lora\",gateway_id=\"gw\",portnum=\"other\"} 0\n"));
    CHECK(contains(out, "x1_lora_exporter_uptime_seconds" + base + " 42\n"));
    CHECK(contains(out, "x1_lora_exporter_nodes_dropped_total" + base + " 0\n"));

    // RF metrics: flags 0x73 -> hop_start 3, hop_limit 3
    CHECK(has_metric(out, id, "meshtastic_x1_rx_rssi_dbm", "-97.5"));
    CHECK(has_metric(out, id, "meshtastic_x1_rx_snr_db", "6.25"));
    CHECK(has_metric(out, id, "meshtastic_x1_hop_start", "3"));
    CHECK(has_metric(out, id, "meshtastic_x1_hop_limit", "3"));
    CHECK(has_metric(out, id, "meshtastic_x1_last_packet_id", "4097"));
    CHECK(has_metric(out, id, "meshtastic_x1_last_seen_timestamp_seconds", "1700001000"));
    CHECK(has_metric(out, id, "meshtastic_x1_packets_total", "8"));
    CHECK(contains(out, "# TYPE meshtastic_x1_packets_total counter\n"));

    // Telemetry by kind
    CHECK(has_metric(out, id, "meshtastic_x1_device_battery_level_percent", "87"));
    CHECK(has_metric(out, id, "meshtastic_x1_device_voltage_volts", "4"));
    CHECK(has_metric(out, id, "meshtastic_x1_device_uptime_seconds", "3600"));
    CHECK(has_metric(out, id, "meshtastic_x1_environment_temperature_celsius", "21.5"));
    CHECK(has_metric(out, id, "meshtastic_x1_air_quality_pm2_5_standard_ug_m3", "8"));
    CHECK(has_metric(out, id, "meshtastic_x1_power_ch1_voltage_volts", "5"));
    CHECK(has_metric(out, id, "meshtastic_x1_local_stats_noise_floor_dbm", "-100"));
    CHECK(has_metric(out, id, "meshtastic_x1_local_stats_num_packets_rx", "20"));
    CHECK(has_metric(out, id, "meshtastic_x1_health_heart_bpm", "72"));
    CHECK(no_metric(out, "meshtastic_x1_device_air_util_tx_percent")); // absent != 0

    // NodeInfo
    CHECK(has_metric(out, id, "meshtastic_x1_nodeinfo_hardware_model", "43"));
    CHECK(has_metric(out, id, "meshtastic_x1_nodeinfo_role", "2"));
    CHECK(has_metric(out, id, "meshtastic_x1_nodeinfo_is_licensed", "1"));
    CHECK(has_metric(out, id, "meshtastic_x1_nodeinfo_is_unmessagable", "1"));
    CHECK(!contains(out, "AB")); // names are never labels

    // Position is opt-in
    CHECK(no_metric(out, "meshtastic_x1_position_latitude_degrees"));
    CHECK(no_metric(out, "meshtastic_x1_position_longitude_degrees"));
    CHECK(!contains(out, "meshtastic_x1_position_"));
    const std::string with_pos = render(s, true);
    CHECK(has_metric(with_pos, id, "meshtastic_x1_position_latitude_degrees", "35.7"));
    CHECK(has_metric(with_pos, id, "meshtastic_x1_position_longitude_degrees", "139.7"));
    CHECK(has_metric(with_pos, id, "meshtastic_x1_position_altitude_meters", "40"));
    CHECK(has_metric(with_pos, id, "meshtastic_x1_position_hdop", "1.5"));

    // Empty store: still exports self metrics, no node series.
    NodeStore empty;
    const std::string eo = render(empty);
    CHECK(contains(eo, "x1_lora_exporter_radio_ready" + base + " 0\n"));
    CHECK(!contains(eo, "meshtastic_x1_rx_rssi_dbm{"));

    // Label escaping
    const std::string esc = render(empty, false, "a\"b\\c\nd");
    CHECK(contains(esc, "gateway_id=\"a\\\"b\\\\c\\nd\""));
}

static bool fail_after_first(const char *, std::size_t, void *ctx) {
    int &calls = *static_cast<int *>(ctx);
    return ++calls < 2;
}
static bool null_sink_ok(const char *, std::size_t, void *ctx) { ++*static_cast<std::size_t *>(ctx); return true; }

static void test_format_failures() {
    NodeStore s;
    s.stats().radio_ready = true;
    FormatOptions o;
    o.gateway_id = "gw";
    int calls = 0;
    CHECK(!format_x1_metrics(s, o, fail_after_first, &calls));
    CHECK(calls == 2); // stops immediately after sink refusal
    std::size_t lines = 0;
    CHECK(format_x1_metrics(s, o, null_sink_ok, &lines) && lines > 0);
    CHECK(!format_x1_metrics(s, o, static_cast<MetricSink>(nullptr), nullptr));

    // Small buffer: never silently truncated, always NUL terminated.
    char small[64];
    std::size_t written = 123;
    CHECK(!format_x1_metrics(s, o, small, sizeof(small), written));
    CHECK(std::strlen(small) == written && written < sizeof(small));
    CHECK(!format_x1_metrics(s, o, nullptr, 10, written) && written == 0);
    char one[1] = {'x'};
    CHECK(!format_x1_metrics(s, o, one, 0, written) && one[0] == 'x');
    CHECK(!format_x1_metrics(s, o, one, 1, written) && one[0] == '\0');

    // Invalid gateway ids rejected
    o.gateway_id = nullptr;
    CHECK(!format_x1_metrics(s, o, null_sink_ok, &lines));
    o.gateway_id = "bad\x01id";
    CHECK(!format_x1_metrics(s, o, null_sink_ok, &lines));
    const std::string long_gw(200, 'g');
    o.gateway_id = long_gw.c_str();
    CHECK(!format_x1_metrics(s, o, null_sink_ok, &lines));
}

int main() {
    test_header();
    test_nonce_and_psk();
    test_telemetry();
    test_position();
    test_nodeinfo();
    test_data_envelope_and_malformed();
    test_fieldvalues();
    test_error_names();
    test_node_store();
    test_format_metrics();
    test_format_failures();
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
