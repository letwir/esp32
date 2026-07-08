#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_BME280.h>
#include <BH1750.h>
#include "sensor.h"
#include "config.h"

static Adafruit_BME280 bme;
static BH1750 lightMeter;
static bool bme_initialized = false;
static bool bh1750_initialized = false;

void sensor_init() {
  // I2Cの開始
  Wire.begin();

  // BME280の初期化 (0x76)
  if (!bme.begin(0x76)) {
    DEBUG_PRINTLN("Warning: BME280 not found at 0x76");
    bme_initialized = false;
  } else {
    DEBUG_PRINTLN("BME280 initialized successfully.");
    bme_initialized = true;
  }

  // BH1750の初期化 (0x23)
  if (!lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE, 0x23)) {
    DEBUG_PRINTLN("Warning: BH1750 not found at 0x23");
    bh1750_initialized = false;
  } else {
    DEBUG_PRINTLN("BH1750 initialized successfully.");
    bh1750_initialized = true;
  }
}

float sensor_read_temp() {
  if (!bme_initialized) return NAN;
  return bme.readTemperature();
}

float sensor_read_hum() {
  if (!bme_initialized) return NAN;
  return bme.readHumidity();
}

float sensor_read_pres() {
  if (!bme_initialized) return NAN;
  return bme.readPressure() / 100.0F; // hPa
}

float sensor_read_lux() {
  if (!bh1750_initialized) return -1.0f;
  return lightMeter.readLightLevel();
}
