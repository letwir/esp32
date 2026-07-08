#include <Arduino.h>
#include <WebServer.h>
#include "exporter.h"
#include "sensor.h"
#include "wifi.h"
#include "config.h"

static WebServer server(80);

void handleMetrics() {
  float temp = sensor_read_temp();
  float hum = sensor_read_hum();
  float pres = sensor_read_pres();
  float lux = sensor_read_lux();

  String message = "";
  
  // 1. 環境センサーメトリクス
  message += "# HELP esp32_temperature_celsius Temperature from BME280 in Celsius\n";
  message += "# TYPE esp32_temperature_celsius gauge\n";
  message += "esp32_temperature_celsius ";
  if (isnan(temp)) message += "nan";
  else message += String(temp, 2);
  message += "\n\n";

  message += "# HELP esp32_humidity_percent Humidity from BME280 in Percent\n";
  message += "# TYPE esp32_humidity_percent gauge\n";
  message += "esp32_humidity_percent ";
  if (isnan(hum)) message += "nan";
  else message += String(hum, 2);
  message += "\n\n";

  message += "# HELP esp32_pressure_hectopascals Barometric pressure from BME280 in hPa\n";
  message += "# TYPE esp32_pressure_hectopascals gauge\n";
  message += "esp32_pressure_hectopascals ";
  if (isnan(pres)) message += "nan";
  else message += String(pres, 2);
  message += "\n\n";

  message += "# HELP esp32_illuminance_lux Light level from BH1750 in Lux\n";
  message += "# TYPE esp32_illuminance_lux gauge\n";
  message += "esp32_illuminance_lux ";
  if (lux < 0) message += "nan";
  else message += String(lux, 2);
  message += "\n\n";

  // 2. WiFiステータスメトリクス
  message += "# HELP esp32_wifi_connected WiFi connection status (1 = connected, 0 = disconnected)\n";
  message += "# TYPE esp32_wifi_connected gauge\n";
  message += "esp32_wifi_connected " + String(wifi_connected() ? 1 : 0) + "\n\n";

  message += "# HELP esp32_wifi_rssi_dbm WiFi signal strength in dBm\n";
  message += "# TYPE esp32_wifi_rssi_dbm gauge\n";
  message += "esp32_wifi_rssi_dbm " + String(wifi_rssi()) + "\n\n";

  message += "# HELP esp32_wifi_reconnect_total Total number of WiFi reconnections since boot\n";
  message += "# TYPE esp32_wifi_reconnect_total counter\n";
  message += "esp32_wifi_reconnect_total " + String(wifi_reconnect_total()) + "\n\n";

  // 3. システムリソースメトリクス
  message += "# HELP esp32_uptime_seconds System uptime in seconds\n";
  message += "# TYPE esp32_uptime_seconds counter\n";
  message += "esp32_uptime_seconds " + String(millis() / 1000) + "\n\n";

  message += "# HELP esp32_heap_size_bytes Total heap memory size in bytes\n";
  message += "# TYPE esp32_heap_size_bytes gauge\n";
  message += "esp32_heap_size_bytes " + String(ESP.getHeapSize()) + "\n\n";

  message += "# HELP esp32_heap_free_bytes Free heap memory size in bytes\n";
  message += "# TYPE esp32_heap_free_bytes gauge\n";
  message += "esp32_heap_free_bytes " + String(ESP.getFreeHeap()) + "\n\n";

  message += "# HELP esp32_heap_min_free_bytes Minimum ever free heap memory since boot in bytes\n";
  message += "# TYPE esp32_heap_min_free_bytes gauge\n";
  message += "esp32_heap_min_free_bytes " + String(ESP.getMinFreeHeap()) + "\n\n";

  message += "# HELP esp32_heap_max_alloc_bytes Maximum allocatable block size in heap in bytes\n";
  message += "# TYPE esp32_heap_max_alloc_bytes gauge\n";
  message += "esp32_heap_max_alloc_bytes " + String(ESP.getMaxAllocHeap()) + "\n\n";

  message += "# HELP esp32_cpu_frequency_mhz CPU running frequency in MHz\n";
  message += "# TYPE esp32_cpu_frequency_mhz gauge\n";
  message += "esp32_cpu_frequency_mhz " + String(ESP.getCpuFreqMHz()) + "\n\n";

  // チップ内蔵温度 (ESP32-S3 などでサポートされている `temperatureRead()` を使用)
  float chip_temp = temperatureRead();
  message += "# HELP esp32_chip_temperature_celsius ESP32 internal chip (die) temperature in Celsius\n";
  message += "# TYPE esp32_chip_temperature_celsius gauge\n";
  message += "esp32_chip_temperature_celsius ";
  if (isnan(chip_temp)) message += "nan";
  else message += String(chip_temp, 2);
  message += "\n";

  server.send(200, "text/plain", message);
}

void handleRoot() {
  float temp = sensor_read_temp();
  float hum = sensor_read_hum();
  float pres = sensor_read_pres();
  float lux = sensor_read_lux();

  String html = "<!DOCTYPE html><html><head><meta charset=\"UTF-8\"><title>ESP32 Sensor Exporter</title>";
  html += "<style>body{font-family:sans-serif;margin:40px;background:#f0f2f5;color:#333;}";
  html += "h1{color:#1a73e8;} table{border-collapse:collapse;width:100%;max-width:500px;background:#fff;box-shadow:0 1px 3px rgba(0,0,0,0.2);}";
  html += "th,td{border:1px solid #ccc;padding:12px;text-align:left;} th{background:#1a73e8;color:#fff;}</style></head><body>";
  html += "<h1>ESP32 Sensor Status</h1>";
  html += "<table><tr><th>Metric</th><th>Value</th></tr>";
  html += "<tr><td>Temperature</td><td>" + (isnan(temp) ? String("N/A") : String(temp, 2) + " &deg;C") + "</td></tr>";
  html += "<tr><td>Humidity</td><td>" + (isnan(hum) ? String("N/A") : String(hum, 2) + " %") + "</td></tr>";
  html += "<tr><td>Pressure</td><td>" + (isnan(pres) ? String("N/A") : String(pres, 2) + " hPa") + "</td></tr>";
  html += "<tr><td>Illuminance</td><td>" + (lux < 0 ? String("N/A") : String(lux, 2) + " lx") + "</td></tr>";
  html += "<tr><td>WiFi Connected</td><td>" + (wifi_connected() ? String("Yes (IP: ") + wifi_ip() + String(")") : String("No")) + "</td></tr>";
  html += "<tr><td>WiFi RSSI</td><td>" + String(wifi_rssi()) + " dBm</td></tr>";
  html += "<tr><td>WiFi Reconnects</td><td>" + String(wifi_reconnect_total()) + " times</td></tr>";
  html += "<tr><td>Uptime</td><td>" + String(millis() / 1000) + " seconds</td></tr>";
  html += "<tr><td>Free Heap</td><td>" + String(ESP.getFreeHeap()) + " bytes</td></tr>";
  html += "<tr><td>Chip Temperature</td><td>" + String(temperatureRead(), 1) + " &deg;C</td></tr>";
  html += "</table>";
  html += "<p><a href=\"/metrics\">Prometheus Metrics Endpoint</a></p>";
  html += "</body></html>";
  
  server.send(200, "text/html", html);
}

void exporter_init() {
  server.on("/", handleRoot);
  server.on("/metrics", handleMetrics);
  server.begin();
  DEBUG_PRINTLN("HTTP server started.");
}

void exporter_loop() {
  server.handleClient();
}
