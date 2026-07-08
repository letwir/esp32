#ifndef SENSOR_H
#define SENSOR_H

#include <Arduino.h>

void sensor_init();
float sensor_read_temp();
float sensor_read_hum();
float sensor_read_pres();
float sensor_read_lux();

#endif // SENSOR_H
