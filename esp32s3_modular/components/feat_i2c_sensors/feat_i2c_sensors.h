#ifndef FEAT_I2C_SENSORS_H
#define FEAT_I2C_SENSORS_H
// Native ESP-IDF v5.5 sensor drivers (no Arduino / third-party libraries):
//   - BME280  (I2C, driver/i2c_master.h)  -> temperature_c, humidity_pct, pressure_hpa
//   - BH1750  (I2C, driver/i2c_master.h)  -> lux
//   - ESP32-S3 internal die temperature (driver/temperature_sensor.h) -> chip_temp_c
// Every init/read returns false (and outputs NAN) if the sensor is absent; nothing aborts.
// Reads are not internally locked: call each sensor from a single task (the metrics httpd worker).
#include <cstdint>

// Create the shared I2C master bus. Idempotent. freq_hz 0 => 100 kHz.
bool feat_i2c_bus_init(int sda_pin, int scl_pin, std::uint32_t freq_hz);

// addr 0 => 0x76 (alternative 0x77). Verifies chip ID 0x60, loads calibration, starts normal mode.
bool feat_bme280_init(std::uint8_t addr);
bool feat_bme280_ready();
// Outputs are NAN and the result is false when the sensor is absent / read fails.
bool feat_bme280_read(float *temperature_c, float *humidity_pct, float *pressure_hpa);

// addr 0 => 0x23 (alternative 0x5C). Power On (0x01) + Continuous High-Res mode (0x10).
bool feat_bh1750_init(std::uint8_t addr);
bool feat_bh1750_ready();
bool feat_bh1750_read(float *lux);  // lux = raw / 1.2

// Internal die temperature sensor (no external hardware).
bool feat_chip_temp_init();
bool feat_chip_temp_read(float *chip_temp_c);

#endif
