#ifndef WIFI_H
#define WIFI_H

#include <Arduino.h>

void wifi_init();
void wifi_loop();
bool wifi_connected();
String wifi_ip();
int wifi_rssi();
uint32_t wifi_reconnect_total();

#endif // WIFI_H
