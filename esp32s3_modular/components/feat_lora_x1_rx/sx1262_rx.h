#ifndef SX1262_RX_H
#define SX1262_RX_H
// Native ESP-IDF SX1262 driver for the Wio-SX1262 on XIAO ESP32-S3 D0-D10.
// STRICTLY RX-ONLY: no transmit opcode exists in this driver.
#include <cstddef>
#include <cstdint>

#ifndef LORA_TX_ENABLED
#define LORA_TX_ENABLED 0
#endif
#if LORA_TX_ENABLED != 0
#error "This driver is strictly RX-only; LoRa TX must remain disabled"
#endif

// XIAO ESP32-S3 GPIO numbers for D0-D10 header pins used by the Wio-SX1262.
constexpr int SX_PIN_DIO1 = 2;   // D1
constexpr int SX_PIN_RST = 3;    // D2
constexpr int SX_PIN_BUSY = 4;   // D3
constexpr int SX_PIN_CS = 5;     // D4
constexpr int SX_PIN_RF_SW = 6;  // D5 (RXEN, held HIGH)
constexpr int SX_PIN_SCK = 7;    // D8
constexpr int SX_PIN_MISO = 8;   // D9
constexpr int SX_PIN_MOSI = 9;   // D10

struct Sx1262Packet {
    std::uint8_t data[255];
    std::size_t len = 0;
    double rssi = 0;  // dBm, packet RSSI
    double snr = 0;   // dB
};

// Resets and configures the radio, then enters continuous RX. Idempotent retry.
bool sx1262_rx_init();
bool sx1262_rx_ready();
// Blocks until the DIO1 ISR signals or timeout_ms elapses (returns true if signalled).
bool sx1262_rx_wait(std::uint32_t timeout_ms);
// Polls IRQ status; returns true and fills out only for a CRC-valid received packet.
// *radio_error is set true if the SPI/radio transaction failed.
bool sx1262_rx_read_packet(Sx1262Packet &out, bool *radio_error = nullptr);
// Counts of packets rejected for CRC/header errors since boot.
std::uint32_t sx1262_rx_crc_errors();

#endif
