#include <Wire.h>
#include <Adafruit_BME280.h>
#include <BH1750.h>
#include <WiFi.h>
#include <WebServer.h>
#include "secrets.h"

Adafruit_BME280 bme;
BH1750 lightMeter;
WebServer server(80);

void handleMetrics() {
  float temp = bme.readTemperature();
  float hum = bme.readHumidity();
  float pres = bme.readPressure() / 100.0F;
  float lux = lightMeter.readLightLevel();

  String message = "";
  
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
  message += "\n";

  server.send(200, "text/plain", message);
}

void handleRoot() {
  float temp = bme.readTemperature();
  float hum = bme.readHumidity();
  float pres = bme.readPressure() / 100.0F;
  float lux = lightMeter.readLightLevel();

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
  html += "</table>";
  html += "<p><a href=\"/metrics\">Prometheus Metrics Endpoint</a></p>";
  html += "</body></html>";
  
  server.send(200, "text/html", html);
}

void WiFiEvent(WiFiEvent_t event) {
  switch (event) {
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
      Serial.println("\nWiFi connection lost! Attempting to reconnect...");
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
      break;
    default:
      break;
  }
}

void setup() {
  Serial.begin(115200);

  // WiFi接続維持用のイベントハンドラ登録
  WiFi.onEvent(WiFiEvent);


  // I2Cの開始
  Wire.begin();

  // BME280の初期化 (0x76)
  if (!bme.begin(0x76)) {
    Serial.println("Warning: BME280 not found at 0x76");
  } else {
    Serial.println("BME280 initialized successfully.");
  }

  // BH1750の初期化 (0x23)
  if (!lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE, 0x23)) {
    Serial.println("Warning: BH1750 not found at 0x23");
  } else {
    Serial.println("BH1750 initialized successfully.");
  }

  // Wi-Fi接続
  Serial.print("Connecting to ");
  Serial.println(WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long startAttemptTime = millis();
  const unsigned long connectionTimeout = 30000; // 30秒タイムアウト
  wl_status_t lastStatus = (wl_status_t)-1;

  while (WiFi.status() != WL_CONNECTED && millis() - startAttemptTime < connectionTimeout) {
    wl_status_t currentStatus = WiFi.status();
    if (currentStatus != lastStatus) {
      Serial.println();
      Serial.print("WiFi Status Changed: ");
      switch (currentStatus) {
        case WL_NO_SSID_AVAIL:
          Serial.println("WL_NO_SSID_AVAIL (SSIDが見つかりません/周波数帯要確認)");
          break;
        case WL_CONNECT_FAILED:
          Serial.println("WL_CONNECT_FAILED (接続失敗/パスワード誤り)");
          break;
        case WL_CONNECTION_LOST:
          Serial.println("WL_CONNECTION_LOST (接続切断)");
          break;
        case WL_DISCONNECTED:
          Serial.println("WL_DISCONNECTED (未接続)");
          break;
        case WL_IDLE_STATUS:
          Serial.println("WL_IDLE_STATUS (待機中)");
          break;
        default:
          Serial.print("Status: ");
          Serial.println(currentStatus);
          break;
      }
      lastStatus = currentStatus;
    }
    Serial.print(".");
    delay(500);
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi connected.");
    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());

    // Web Serverの設定
    server.on("/", handleRoot);
    server.on("/metrics", handleMetrics);
    server.begin();
    Serial.println("HTTP server started.");
  } else {
    Serial.println("\nWiFi connection failed or timed out.");
    Serial.println("Running in offline mode. Web Server is NOT started.");
  }
}

void loop() {
  server.handleClient();
  delay(2);
}
