#include "feat_i2c_sensors.h"

#include <cmath>
#include <cstring>

#include "driver/i2c_master.h"
#include "driver/temperature_sensor.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {
const char *TAG = "i2c_sensors";
constexpr int kXferTimeoutMs = 100;

i2c_master_bus_handle_t g_bus = nullptr;

// ---------------------------------------------------------------- BME280
struct Bme280Calib {
    std::uint16_t T1;
    std::int16_t T2, T3;
    std::uint16_t P1;
    std::int16_t P2, P3, P4, P5, P6, P7, P8, P9;
    std::uint8_t H1;
    std::int16_t H2;
    std::uint8_t H3;
    std::int16_t H4, H5;
    std::int8_t H6;
};
i2c_master_dev_handle_t g_bme = nullptr;
Bme280Calib g_cal{};

std::uint16_t u16le(const std::uint8_t *p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::int16_t s16le(const std::uint8_t *p) { return static_cast<std::int16_t>(u16le(p)); }

bool add_device(std::uint8_t addr, i2c_master_dev_handle_t *out) {
    i2c_device_config_t dc;
    std::memset(&dc, 0, sizeof(dc));
    dc.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dc.device_address = addr;
    dc.scl_speed_hz = 100000;
    return i2c_master_bus_add_device(g_bus, &dc, out) == ESP_OK;
}

bool bme_read_regs(std::uint8_t reg, std::uint8_t *buf, std::size_t n) {
    return i2c_master_transmit_receive(g_bme, &reg, 1, buf, n, kXferTimeoutMs) == ESP_OK;
}

bool bme_write_reg(std::uint8_t reg, std::uint8_t val) {
    const std::uint8_t d[2] = {reg, val};
    return i2c_master_transmit(g_bme, d, sizeof(d), kXferTimeoutMs) == ESP_OK;
}

// Bosch BME280 datasheet reference compensation (section 4.2.3, 32/64-bit integer variant).
std::int32_t g_t_fine = 0;

std::int32_t bosch_comp_temp(std::int32_t adc_T) {
    const std::int32_t var1 =
        (((adc_T >> 3) - (static_cast<std::int32_t>(g_cal.T1) << 1)) * static_cast<std::int32_t>(g_cal.T2)) >> 11;
    const std::int32_t d = (adc_T >> 4) - static_cast<std::int32_t>(g_cal.T1);
    const std::int32_t var2 = (((d * d) >> 12) * static_cast<std::int32_t>(g_cal.T3)) >> 14;
    g_t_fine = var1 + var2;
    return (g_t_fine * 5 + 128) >> 8;  // 0.01 degC
}

// Returns Pa in Q24.8; 0 on invalid calibration.
std::uint32_t bosch_comp_press(std::int32_t adc_P) {
    std::int64_t var1 = static_cast<std::int64_t>(g_t_fine) - 128000;
    std::int64_t var2 = var1 * var1 * static_cast<std::int64_t>(g_cal.P6);
    var2 = var2 + ((var1 * static_cast<std::int64_t>(g_cal.P5)) << 17);
    var2 = var2 + (static_cast<std::int64_t>(g_cal.P4) << 35);
    var1 = ((var1 * var1 * static_cast<std::int64_t>(g_cal.P3)) >> 8) +
           ((var1 * static_cast<std::int64_t>(g_cal.P2)) << 12);
    var1 = (((static_cast<std::int64_t>(1) << 47) + var1) * static_cast<std::int64_t>(g_cal.P1)) >> 33;
    if (var1 == 0) return 0;
    std::int64_t p = 1048576 - adc_P;
    p = (((p << 31) - var2) * 3125) / var1;
    var1 = (static_cast<std::int64_t>(g_cal.P9) * (p >> 13) * (p >> 13)) >> 25;
    var2 = (static_cast<std::int64_t>(g_cal.P8) * p) >> 19;
    p = ((p + var1 + var2) >> 8) + (static_cast<std::int64_t>(g_cal.P7) << 4);
    return static_cast<std::uint32_t>(p);
}

// Returns %RH in Q22.10.
std::uint32_t bosch_comp_hum(std::int32_t adc_H) {
    std::int32_t v = g_t_fine - 76800;
    v = (((((adc_H << 14) - (static_cast<std::int32_t>(g_cal.H4) << 20) -
            (static_cast<std::int32_t>(g_cal.H5) * v)) +
           16384) >>
          15) *
         (((((((v * static_cast<std::int32_t>(g_cal.H6)) >> 10) *
              (((v * static_cast<std::int32_t>(g_cal.H3)) >> 11) + 32768)) >>
             10) +
            2097152) *
               static_cast<std::int32_t>(g_cal.H2) +
           8192) >>
          14));
    v = v - (((((v >> 15) * (v >> 15)) >> 7) * static_cast<std::int32_t>(g_cal.H1)) >> 4);
    v = (v < 0) ? 0 : v;
    v = (v > 419430400) ? 419430400 : v;
    return static_cast<std::uint32_t>(v >> 12);
}

// ---------------------------------------------------------------- BH1750
i2c_master_dev_handle_t g_bh = nullptr;
constexpr std::uint8_t kBhPowerOn = 0x01;
constexpr std::uint8_t kBhContHRes = 0x10;

// ---------------------------------------------------------------- chip temp
temperature_sensor_handle_t g_tsens = nullptr;
}  // namespace

bool feat_i2c_bus_init(int sda_pin, int scl_pin, std::uint32_t freq_hz) {
    (void)freq_hz;  // per-device speed is set in add_device (100 kHz)
    if (g_bus != nullptr) return true;
    i2c_master_bus_config_t bc;
    std::memset(&bc, 0, sizeof(bc));
    bc.i2c_port = I2C_NUM_0;
    bc.sda_io_num = static_cast<gpio_num_t>(sda_pin);
    bc.scl_io_num = static_cast<gpio_num_t>(scl_pin);
    bc.clk_source = I2C_CLK_SRC_DEFAULT;
    bc.glitch_ignore_cnt = 7;
    bc.flags.enable_internal_pullup = 1;
    const esp_err_t e = i2c_new_master_bus(&bc, &g_bus);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "i2c_new_master_bus(SDA=%d,SCL=%d) failed: %s", sda_pin, scl_pin, esp_err_to_name(e));
        g_bus = nullptr;
        return false;
    }
    ESP_LOGI(TAG, "I2C bus up (SDA=%d SCL=%d)", sda_pin, scl_pin);
    return true;
}

bool feat_bme280_init(std::uint8_t addr) {
    if (g_bme != nullptr) return true;
    if (g_bus == nullptr) return false;
    if (addr == 0) addr = 0x76;
    if (i2c_master_probe(g_bus, addr, kXferTimeoutMs) != ESP_OK) {
        ESP_LOGW(TAG, "BME280 not found at 0x%02x", addr);
        return false;
    }
    if (!add_device(addr, &g_bme)) {
        g_bme = nullptr;
        return false;
    }
    auto fail = [&](const char *why) {
        ESP_LOGW(TAG, "BME280 init failed: %s", why);
        i2c_master_bus_rm_device(g_bme);
        g_bme = nullptr;
        return false;
    };
    std::uint8_t id = 0;
    if (!bme_read_regs(0xD0, &id, 1)) return fail("chip id read");
    if (id != 0x60) return fail("chip id != 0x60 (BMP280/other?)");
    if (!bme_write_reg(0xE0, 0xB6)) return fail("soft reset");  // reset
    vTaskDelay(pdMS_TO_TICKS(10));

    std::uint8_t c1[26];  // 0x88..0xA1
    std::uint8_t c2[7];   // 0xE1..0xE7
    if (!bme_read_regs(0x88, c1, sizeof(c1)) || !bme_read_regs(0xE1, c2, sizeof(c2))) return fail("calibration read");
    g_cal.T1 = u16le(&c1[0]);
    g_cal.T2 = s16le(&c1[2]);
    g_cal.T3 = s16le(&c1[4]);
    g_cal.P1 = u16le(&c1[6]);
    g_cal.P2 = s16le(&c1[8]);
    g_cal.P3 = s16le(&c1[10]);
    g_cal.P4 = s16le(&c1[12]);
    g_cal.P5 = s16le(&c1[14]);
    g_cal.P6 = s16le(&c1[16]);
    g_cal.P7 = s16le(&c1[18]);
    g_cal.P8 = s16le(&c1[20]);
    g_cal.P9 = s16le(&c1[22]);
    g_cal.H1 = c1[25];  // 0xA1
    g_cal.H2 = s16le(&c2[0]);
    g_cal.H3 = c2[2];
    g_cal.H4 = static_cast<std::int16_t>((static_cast<std::int16_t>(static_cast<std::int8_t>(c2[3])) * 16) |
                                         (c2[4] & 0x0F));
    g_cal.H5 = static_cast<std::int16_t>((static_cast<std::int16_t>(static_cast<std::int8_t>(c2[5])) * 16) |
                                         (c2[4] >> 4));
    g_cal.H6 = static_cast<std::int8_t>(c2[6]);

    // ctrl_hum must be written before ctrl_meas. osrs x1 for all, normal mode, 1 s standby, filter off.
    if (!bme_write_reg(0xF2, 0x01)) return fail("ctrl_hum");
    if (!bme_write_reg(0xF5, 0xA0)) return fail("config");
    if (!bme_write_reg(0xF4, 0x27)) return fail("ctrl_meas");
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_LOGI(TAG, "BME280 ready at 0x%02x", addr);
    return true;
}

bool feat_bme280_ready() { return g_bme != nullptr; }

bool feat_bme280_read(float *temperature_c, float *humidity_pct, float *pressure_hpa) {
    float t = NAN, h = NAN, p = NAN;
    bool ok = false;
    std::uint8_t d[8];
    if (g_bme != nullptr && bme_read_regs(0xF7, d, sizeof(d))) {
        const std::int32_t adc_P = (static_cast<std::int32_t>(d[0]) << 12) | (static_cast<std::int32_t>(d[1]) << 4) | (d[2] >> 4);
        const std::int32_t adc_T = (static_cast<std::int32_t>(d[3]) << 12) | (static_cast<std::int32_t>(d[4]) << 4) | (d[5] >> 4);
        const std::int32_t adc_H = (static_cast<std::int32_t>(d[6]) << 8) | d[7];
        if (adc_T != 0x80000) {  // 0x80000 => measurement skipped / not ready
            t = static_cast<float>(bosch_comp_temp(adc_T)) / 100.0f;
            if (adc_P != 0x80000) {
                const std::uint32_t pp = bosch_comp_press(adc_P);
                if (pp != 0) p = static_cast<float>(pp) / 256.0f / 100.0f;  // Q24.8 Pa -> hPa
            }
            if (adc_H != 0x8000) h = static_cast<float>(bosch_comp_hum(adc_H)) / 1024.0f;
            ok = std::isfinite(t);
        }
    }
    if (temperature_c != nullptr) *temperature_c = t;
    if (humidity_pct != nullptr) *humidity_pct = h;
    if (pressure_hpa != nullptr) *pressure_hpa = p;
    return ok;
}

bool feat_bh1750_init(std::uint8_t addr) {
    if (g_bh != nullptr) return true;
    if (g_bus == nullptr) return false;
    if (addr == 0) addr = 0x23;
    if (i2c_master_probe(g_bus, addr, kXferTimeoutMs) != ESP_OK) {
        ESP_LOGW(TAG, "BH1750 not found at 0x%02x", addr);
        return false;
    }
    if (!add_device(addr, &g_bh)) {
        g_bh = nullptr;
        return false;
    }
    if (i2c_master_transmit(g_bh, &kBhPowerOn, 1, kXferTimeoutMs) != ESP_OK ||
        i2c_master_transmit(g_bh, &kBhContHRes, 1, kXferTimeoutMs) != ESP_OK) {
        ESP_LOGW(TAG, "BH1750 init failed");
        i2c_master_bus_rm_device(g_bh);
        g_bh = nullptr;
        return false;
    }
    vTaskDelay(pdMS_TO_TICKS(180));  // first high-res conversion
    ESP_LOGI(TAG, "BH1750 ready at 0x%02x", addr);
    return true;
}

bool feat_bh1750_ready() { return g_bh != nullptr; }

bool feat_bh1750_read(float *lux) {
    float v = NAN;
    bool ok = false;
    std::uint8_t d[2];
    if (g_bh != nullptr && i2c_master_receive(g_bh, d, sizeof(d), kXferTimeoutMs) == ESP_OK) {
        const std::uint16_t raw = static_cast<std::uint16_t>((d[0] << 8) | d[1]);
        v = static_cast<float>(raw) / 1.2f;
        ok = true;
    }
    if (lux != nullptr) *lux = v;
    return ok;
}

bool feat_chip_temp_init() {
    if (g_tsens != nullptr) return true;
    temperature_sensor_config_t cfg = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    temperature_sensor_handle_t h = nullptr;
    esp_err_t e = temperature_sensor_install(&cfg, &h);
    if (e == ESP_OK) e = temperature_sensor_enable(h);
    if (e != ESP_OK) {
        ESP_LOGW(TAG, "chip temperature sensor init failed: %s", esp_err_to_name(e));
        if (h != nullptr) temperature_sensor_uninstall(h);
        return false;
    }
    g_tsens = h;
    return true;
}

bool feat_chip_temp_read(float *chip_temp_c) {
    float v = NAN;
    bool ok = false;
    if (g_tsens != nullptr && temperature_sensor_get_celsius(g_tsens, &v) == ESP_OK && std::isfinite(v)) {
        ok = true;
    } else {
        v = NAN;
    }
    if (chip_temp_c != nullptr) *chip_temp_c = v;
    return ok;
}
