#ifndef FEAT_SENSE_MIC_H
#define FEAT_SENSE_MIC_H
// XIAO ESP32-S3 Sense PDM microphone (CLK=GPIO42, DATA=GPIO41), RMS sampler task.
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Starts the sampler task (I2S is initialised inside the task).
bool feat_sense_mic_start();
bool feat_sense_mic_ready();
// Normalised RMS in 0..1, NAN until the mic is ready or after a failed read.
double feat_sense_mic_rms();
// nullptr until the I2S channel was initialised successfully.
TaskHandle_t feat_sense_mic_task();

#endif
