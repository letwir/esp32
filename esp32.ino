#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <Adafruit_BME280.h>
#include <BH1750.h>

#include "config.h"
#include "sensor.h"
#include "wifi.h"
#include "exporter.h"

void setup() {
#if DEBUG_SERIAL
  Serial.begin(115200);
  delay(1000);
  Serial.println("System starting...");
#endif

  sensor_init();
  wifi_init();
  exporter_init();
}

void loop() {
  wifi_loop();
  exporter_loop();
  delay(2);
}
