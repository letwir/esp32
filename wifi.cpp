#include <Arduino.h>
#include <WiFi.h>
#include "wifi.h"
#include "secrets.h"
#include "config.h"

static uint32_t reconnect_count = 0;
static unsigned long last_connect_attempt = 0;
static const unsigned long connection_timeout = 30000; // 30s
static const unsigned long retry_interval = 15000;    // 15s (loop fallback)

void WiFiEvent(WiFiEvent_t event) {
  switch (event) {
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
      DEBUG_PRINTLN("\nWiFi connection lost! Attempting to reconnect...");
      // 再接続を試みる
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
      reconnect_count++;
      last_connect_attempt = millis();
      break;
    default:
      break;
  }
}

void wifi_init() {
  DEBUG_PRINT("Connecting to ");
  DEBUG_PRINTLN(WIFI_SSID);

  WiFi.onEvent(WiFiEvent);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(WIFI_HOSTNAME);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  last_connect_attempt = millis();

  unsigned long startAttemptTime = millis();
  wl_status_t lastStatus = (wl_status_t)-1;

  while (WiFi.status() != WL_CONNECTED && millis() - startAttemptTime < connection_timeout) {
    wl_status_t currentStatus = WiFi.status();
    if (currentStatus != lastStatus) {
      DEBUG_PRINTLN();
      DEBUG_PRINT("WiFi Status Changed: ");
      switch (currentStatus) {
        case WL_NO_SSID_AVAIL:
          DEBUG_PRINTLN("WL_NO_SSID_AVAIL (SSIDが見つかりません/周波数帯要確認)");
          break;
        case WL_CONNECT_FAILED:
          DEBUG_PRINTLN("WL_CONNECT_FAILED (接続失敗/パスワード誤り)");
          break;
        case WL_CONNECTION_LOST:
          DEBUG_PRINTLN("WL_CONNECTION_LOST (接続切断)");
          break;
        case WL_DISCONNECTED:
          DEBUG_PRINTLN("WL_DISCONNECTED (未接続)");
          break;
        case WL_IDLE_STATUS:
          DEBUG_PRINTLN("WL_IDLE_STATUS (待機中)");
          break;
        default:
          DEBUG_PRINT("Status: ");
          DEBUG_PRINTLN(currentStatus);
          break;
      }
      lastStatus = currentStatus;
    }
    DEBUG_PRINT(".");
    delay(500);
  }

  if (WiFi.status() == WL_CONNECTED) {
    DEBUG_PRINTLN("\nWiFi connected.");
    DEBUG_PRINT("IP Address: ");
    DEBUG_PRINTLN(WiFi.localIP());
  } else {
    DEBUG_PRINTLN("\nWiFi connection failed or timed out.");
    DEBUG_PRINTLN("Running in offline mode.");
  }
}

void wifi_loop() {
  // セーフティネット：何らかの理由で未接続かつ、最後の接続試行から15秒以上経っている場合
  if (WiFi.status() != WL_CONNECTED && (millis() - last_connect_attempt > retry_interval)) {
    DEBUG_PRINTLN("\nWiFi status not connected. Retrying from wifi_loop...");
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    reconnect_count++;
    last_connect_attempt = millis();
  }
}

bool wifi_connected() {
  return WiFi.status() == WL_CONNECTED;
}

String wifi_ip() {
  if (WiFi.status() == WL_CONNECTED) {
    return WiFi.localIP().toString();
  }
  return "0.0.0.0";
}

int wifi_rssi() {
  if (WiFi.status() == WL_CONNECTED) {
    return WiFi.RSSI();
  }
  return -100; // 未接続時は -100 dBm とする
}

uint32_t wifi_reconnect_total() {
  return reconnect_count;
}
