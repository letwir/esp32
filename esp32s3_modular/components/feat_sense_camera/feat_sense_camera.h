#ifndef FEAT_SENSE_CAMERA_H
#define FEAT_SENSE_CAMERA_H
// XIAO ESP32-S3 Sense OV2640 (QVGA JPEG, frame buffer in PSRAM).
#include "esp_err.h"
#include "esp_http_server.h"

bool feat_sense_camera_init();
bool feat_sense_camera_ready();
// GET handler body for /snapshot.jpg (does NOT apply access control; the HTTP layer does).
esp_err_t feat_sense_camera_snapshot_handler(httpd_req_t *req);

#endif
