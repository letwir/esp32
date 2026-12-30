// Strictly RX-only SX1262 driver (ESP-IDF native SPI master + GPIO).
// Meshtastic JP LONG_FAST slot 12: 923.375 MHz, BW250, SF11, CR4/5, sync 0x2B.
#include "sx1262_rx.h"

#include <cstdint>
#include <cstring>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

namespace {
const char *TAG = "sx1262";

// --- SX1262 opcodes actually used (receive / configuration only) ---
constexpr std::uint8_t OP_SET_STANDBY = 0x80;
constexpr std::uint8_t OP_SET_RX = 0x82;
constexpr std::uint8_t OP_SET_PACKET_TYPE = 0x8A;
constexpr std::uint8_t OP_SET_RF_FREQUENCY = 0x86;
constexpr std::uint8_t OP_SET_MODULATION_PARAMS = 0x8B;
constexpr std::uint8_t OP_SET_PACKET_PARAMS = 0x8C;
constexpr std::uint8_t OP_SET_BUFFER_BASE = 0x8F;
constexpr std::uint8_t OP_SET_REGULATOR_MODE = 0x96;
constexpr std::uint8_t OP_SET_DIO3_TCXO = 0x97;
constexpr std::uint8_t OP_CALIBRATE_IMAGE = 0x98;
constexpr std::uint8_t OP_SET_DIO2_RF_SWITCH = 0x9D;
constexpr std::uint8_t OP_CALIBRATE = 0x89;
constexpr std::uint8_t OP_SET_DIO_IRQ_PARAMS = 0x08;
constexpr std::uint8_t OP_CLEAR_IRQ_STATUS = 0x02;
constexpr std::uint8_t OP_GET_IRQ_STATUS = 0x12;
constexpr std::uint8_t OP_GET_RX_BUFFER_STATUS = 0x13;
constexpr std::uint8_t OP_GET_PACKET_STATUS = 0x14;
constexpr std::uint8_t OP_READ_BUFFER = 0x1E;
constexpr std::uint8_t OP_WRITE_REGISTER = 0x0D;
constexpr std::uint8_t OP_READ_REGISTER = 0x1D;

constexpr std::uint16_t REG_SYNC_WORD = 0x0740;
constexpr std::uint16_t REG_RX_GAIN = 0x08AC;

constexpr std::uint16_t IRQ_RX_DONE = 0x0002;
constexpr std::uint16_t IRQ_HEADER_ERR = 0x0020;
constexpr std::uint16_t IRQ_CRC_ERR = 0x0040;
constexpr std::uint16_t IRQ_TIMEOUT = 0x0200;
constexpr std::uint16_t IRQ_MASK = IRQ_RX_DONE | IRQ_HEADER_ERR | IRQ_CRC_ERR | IRQ_TIMEOUT;

constexpr std::uint64_t FREQ_HZ = 923375000ULL;
constexpr std::uint32_t FREQ_STEPS = static_cast<std::uint32_t>((FREQ_HZ << 25) / 32000000ULL);

spi_device_handle_t g_spi = nullptr;
SemaphoreHandle_t g_irq_sem = nullptr;
bool g_ready = false;
bool g_isr_installed = false;
std::uint32_t g_crc_errors = 0;

void IRAM_ATTR dio1_isr(void *) {
    BaseType_t woken = pdFALSE;
    if (g_irq_sem != nullptr) xSemaphoreGiveFromISR(g_irq_sem, &woken);
    if (woken) portYIELD_FROM_ISR();
}

bool wait_busy(std::uint32_t timeout_ms) {
    const std::int64_t deadline = esp_timer_get_time() + static_cast<std::int64_t>(timeout_ms) * 1000;
    while (gpio_get_level(static_cast<gpio_num_t>(SX_PIN_BUSY)) != 0) {
        if (esp_timer_get_time() > deadline) return false;
        esp_rom_delay_us(50);
    }
    return true;
}

// Full-duplex transaction: tx holds opcode + arguments (+ NOP padding for reads);
// rx (optional) receives the same-length response (rx[0] = status byte slot).
bool transact(const std::uint8_t *tx, std::uint8_t *rx, std::size_t len) {
    if (g_spi == nullptr || len == 0 || len > 260) return false;
    if (!wait_busy(1000)) return false;
    spi_transaction_t t{};
    t.length = len * 8;
    t.tx_buffer = tx;
    t.rx_buffer = rx;
    return spi_device_transmit(g_spi, &t) == ESP_OK;
}

bool command(std::uint8_t op, const std::uint8_t *args, std::size_t n) {
    std::uint8_t buf[16];
    if (n + 1 > sizeof(buf)) return false;
    buf[0] = op;
    if (n > 0) std::memcpy(buf + 1, args, n);
    return transact(buf, nullptr, n + 1);
}

bool write_register(std::uint16_t addr, const std::uint8_t *data, std::size_t n) {
    std::uint8_t buf[16];
    if (n + 3 > sizeof(buf)) return false;
    buf[0] = OP_WRITE_REGISTER;
    buf[1] = static_cast<std::uint8_t>(addr >> 8);
    buf[2] = static_cast<std::uint8_t>(addr & 0xFF);
    std::memcpy(buf + 3, data, n);
    return transact(buf, nullptr, n + 3);
}

bool read_register(std::uint16_t addr, std::uint8_t &value) {
    std::uint8_t tx[5] = {OP_READ_REGISTER, static_cast<std::uint8_t>(addr >> 8),
                          static_cast<std::uint8_t>(addr & 0xFF), 0x00, 0x00};
    std::uint8_t rx[5]{};
    if (!transact(tx, rx, sizeof(tx))) return false;
    value = rx[4];
    return true;
}

bool clear_irq(std::uint16_t mask) {
    const std::uint8_t a[2] = {static_cast<std::uint8_t>(mask >> 8), static_cast<std::uint8_t>(mask & 0xFF)};
    return command(OP_CLEAR_IRQ_STATUS, a, 2);
}

bool get_irq(std::uint16_t &irq) {
    const std::uint8_t tx[4] = {OP_GET_IRQ_STATUS, 0, 0, 0};
    std::uint8_t rx[4]{};
    if (!transact(tx, rx, sizeof(tx))) return false;
    irq = static_cast<std::uint16_t>((rx[2] << 8) | rx[3]);
    return true;
}

bool configure_radio() {
    // RXEN held HIGH for the whole session; DIO2 drives the TX path switch.
    gpio_set_level(static_cast<gpio_num_t>(SX_PIN_RF_SW), 1);

    // Hardware reset.
    gpio_set_level(static_cast<gpio_num_t>(SX_PIN_RST), 0);
    vTaskDelay(pdMS_TO_TICKS(5));
    gpio_set_level(static_cast<gpio_num_t>(SX_PIN_RST), 1);
    vTaskDelay(pdMS_TO_TICKS(20));
    if (!wait_busy(1000)) return false;

    const std::uint8_t standby_rc[1] = {0x00};
    if (!command(OP_SET_STANDBY, standby_rc, 1)) return false;
    const std::uint8_t pkt_lora[1] = {0x01};
    if (!command(OP_SET_PACKET_TYPE, pkt_lora, 1)) return false;

    // DIO3 supplies 1.8 V to the TCXO, 5 ms startup (320 * 15.625 us = 0x000140).
    const std::uint8_t tcxo[4] = {0x02, 0x00, 0x01, 0x40};
    if (!command(OP_SET_DIO3_TCXO, tcxo, 4)) return false;
    const std::uint8_t reg_dcdc[1] = {0x01};
    if (!command(OP_SET_REGULATOR_MODE, reg_dcdc, 1)) return false;

    // Calibrate all blocks (TCXO must be running first), then image for 902-928 MHz.
    const std::uint8_t cal_all[1] = {0x7F};
    if (!command(OP_CALIBRATE, cal_all, 1)) return false;
    vTaskDelay(pdMS_TO_TICKS(10));
    if (!wait_busy(1000)) return false;
    if (!command(OP_SET_STANDBY, standby_rc, 1)) return false;
    const std::uint8_t cal_img[2] = {0xE1, 0xE9};
    if (!command(OP_CALIBRATE_IMAGE, cal_img, 2)) return false;
    if (!wait_busy(1000)) return false;

    const std::uint8_t dio2_sw[1] = {0x01};
    if (!command(OP_SET_DIO2_RF_SWITCH, dio2_sw, 1)) return false;

    const std::uint8_t freq[4] = {static_cast<std::uint8_t>(FREQ_STEPS >> 24),
                                  static_cast<std::uint8_t>(FREQ_STEPS >> 16),
                                  static_cast<std::uint8_t>(FREQ_STEPS >> 8),
                                  static_cast<std::uint8_t>(FREQ_STEPS)};
    if (!command(OP_SET_RF_FREQUENCY, freq, 4)) return false;

    // SF11 (0x0B), BW 250 kHz (0x05), CR 4/5 (0x01), LDRO off (symbol 8.19 ms < 16.38 ms).
    const std::uint8_t mod[4] = {0x0B, 0x05, 0x01, 0x00};
    if (!command(OP_SET_MODULATION_PARAMS, mod, 4)) return false;
    // Preamble 16, explicit header (0), max payload 255, CRC on (1), standard IQ (0).
    const std::uint8_t pkt[6] = {0x00, 0x10, 0x00, 0xFF, 0x01, 0x00};
    if (!command(OP_SET_PACKET_PARAMS, pkt, 6)) return false;
    const std::uint8_t base[2] = {0x00, 0x00};
    if (!command(OP_SET_BUFFER_BASE, base, 2)) return false;

    // Sync word 0x2B (private/Meshtastic) -> 0x24 0xB4.
    const std::uint8_t sync[2] = {0x24, 0xB4};
    if (!write_register(REG_SYNC_WORD, sync, 2)) return false;
    // Boosted RX gain.
    const std::uint8_t gain[1] = {0x96};
    if (!write_register(REG_RX_GAIN, gain, 1)) return false;
    std::uint8_t verify = 0;
    if (!read_register(REG_RX_GAIN, verify) || verify != 0x96) {
        ESP_LOGW(TAG, "RX gain register verify failed (0x%02X); radio not responding", verify);
        return false;
    }

    // IRQ: RxDone/HeaderErr/CrcErr/Timeout, all routed to DIO1 only.
    const std::uint8_t irq[8] = {static_cast<std::uint8_t>(IRQ_MASK >> 8), static_cast<std::uint8_t>(IRQ_MASK & 0xFF),
                                 static_cast<std::uint8_t>(IRQ_MASK >> 8), static_cast<std::uint8_t>(IRQ_MASK & 0xFF),
                                 0x00, 0x00, 0x00, 0x00};
    if (!command(OP_SET_DIO_IRQ_PARAMS, irq, 8)) return false;
    if (!clear_irq(0xFFFF)) return false;

    // Continuous receive (timeout 0xFFFFFF).
    const std::uint8_t rx_cont[3] = {0xFF, 0xFF, 0xFF};
    return command(OP_SET_RX, rx_cont, 3);
}

bool setup_hw() {
    if (g_spi != nullptr) return true;
    gpio_config_t out{};
    out.pin_bit_mask = (1ULL << SX_PIN_RST) | (1ULL << SX_PIN_RF_SW);
    out.mode = GPIO_MODE_OUTPUT;
    if (gpio_config(&out) != ESP_OK) return false;
    gpio_set_level(static_cast<gpio_num_t>(SX_PIN_RST), 1);
    gpio_set_level(static_cast<gpio_num_t>(SX_PIN_RF_SW), 1);

    gpio_config_t busy{};
    busy.pin_bit_mask = 1ULL << SX_PIN_BUSY;
    busy.mode = GPIO_MODE_INPUT;
    if (gpio_config(&busy) != ESP_OK) return false;

    gpio_config_t dio1{};
    dio1.pin_bit_mask = 1ULL << SX_PIN_DIO1;
    dio1.mode = GPIO_MODE_INPUT;
    dio1.intr_type = GPIO_INTR_POSEDGE;
    if (gpio_config(&dio1) != ESP_OK) return false;

    if (g_irq_sem == nullptr) g_irq_sem = xSemaphoreCreateBinary();
    if (g_irq_sem == nullptr) return false;
    const esp_err_t isr = gpio_install_isr_service(0);
    if (isr != ESP_OK && isr != ESP_ERR_INVALID_STATE) return false;
    if (!g_isr_installed) {
        if (gpio_isr_handler_add(static_cast<gpio_num_t>(SX_PIN_DIO1), dio1_isr, nullptr) != ESP_OK) return false;
        g_isr_installed = true;
    }

    spi_bus_config_t bus{};
    bus.mosi_io_num = SX_PIN_MOSI;
    bus.miso_io_num = SX_PIN_MISO;
    bus.sclk_io_num = SX_PIN_SCK;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = 300;
    if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;
    spi_device_interface_config_t dev{};
    dev.clock_speed_hz = 8 * 1000 * 1000;
    dev.mode = 0;
    dev.spics_io_num = SX_PIN_CS;
    dev.queue_size = 2;
    if (spi_bus_add_device(SPI2_HOST, &dev, &g_spi) != ESP_OK) {
        spi_bus_free(SPI2_HOST);
        g_spi = nullptr;
        return false;
    }
    return true;
}
}  // namespace

bool sx1262_rx_init() {
    g_ready = false;
    if (!setup_hw()) {
        ESP_LOGE(TAG, "SPI/GPIO setup failed");
        return false;
    }
    g_ready = configure_radio();
    ESP_LOGI(TAG, "RX-only init %s (923.375 MHz SF11 BW250 CR4/5)", g_ready ? "ok" : "FAILED");
    return g_ready;
}

bool sx1262_rx_ready() { return g_ready; }

bool sx1262_rx_wait(std::uint32_t timeout_ms) {
    if (g_irq_sem == nullptr) {
        vTaskDelay(pdMS_TO_TICKS(timeout_ms));
        return false;
    }
    return xSemaphoreTake(g_irq_sem, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

std::uint32_t sx1262_rx_crc_errors() { return g_crc_errors; }

bool sx1262_rx_read_packet(Sx1262Packet &out, bool *radio_error) {
    if (radio_error != nullptr) *radio_error = false;
    if (!g_ready) return false;
    std::uint16_t irq = 0;
    if (!get_irq(irq)) {
        if (radio_error != nullptr) *radio_error = true;
        return false;
    }
    if ((irq & (IRQ_RX_DONE | IRQ_HEADER_ERR | IRQ_CRC_ERR | IRQ_TIMEOUT)) == 0) return false;
    if (!clear_irq(irq & IRQ_MASK)) {
        if (radio_error != nullptr) *radio_error = true;
        return false;
    }
    if ((irq & (IRQ_CRC_ERR | IRQ_HEADER_ERR)) != 0 || (irq & IRQ_RX_DONE) == 0) {
        if ((irq & (IRQ_CRC_ERR | IRQ_HEADER_ERR)) != 0) ++g_crc_errors;
        return false;  // Continuous RX keeps the receiver armed.
    }

    // GetRxBufferStatus -> payload length + start pointer.
    const std::uint8_t st_tx[4] = {OP_GET_RX_BUFFER_STATUS, 0, 0, 0};
    std::uint8_t st_rx[4]{};
    if (!transact(st_tx, st_rx, sizeof(st_tx))) {
        if (radio_error != nullptr) *radio_error = true;
        return false;
    }
    const std::size_t len = st_rx[2];
    const std::uint8_t start = st_rx[3];
    if (len == 0 || len > sizeof(out.data)) return false;

    // ReadBuffer: opcode, offset, NOP, then payload bytes.
    std::uint8_t tx[3 + 255]{};
    std::uint8_t rx[3 + 255]{};
    tx[0] = OP_READ_BUFFER;
    tx[1] = start;
    if (!transact(tx, rx, 3 + len)) {
        if (radio_error != nullptr) *radio_error = true;
        return false;
    }
    std::memcpy(out.data, rx + 3, len);
    out.len = len;

    // GetPacketStatus -> RssiPkt, SnrPkt, SignalRssiPkt.
    const std::uint8_t ps_tx[5] = {OP_GET_PACKET_STATUS, 0, 0, 0, 0};
    std::uint8_t ps_rx[5]{};
    if (!transact(ps_tx, ps_rx, sizeof(ps_tx))) {
        if (radio_error != nullptr) *radio_error = true;
        return false;
    }
    out.rssi = -static_cast<double>(ps_rx[2]) / 2.0;
    out.snr = static_cast<double>(static_cast<std::int8_t>(ps_rx[3])) / 4.0;
    return true;
}
