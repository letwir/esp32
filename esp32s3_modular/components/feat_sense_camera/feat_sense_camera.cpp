#include "feat_sense_camera.h"

#include "esp_camera.h"
#include "esp_log.h"

namespace {
const char *TAG = "sense_cam";
volatile bool g_ready = false;
}  // namespace

bool feat_sense_camera_init() {
    camera_config_t c{};
    c.pin_pwdn = -1;
    c.pin_reset = -1;
    c.pin_xclk = 10;
    c.pin_sccb_sda = 40;
    c.pin_sccb_scl = 39;
    c.pin_d0 = 15;
    c.pin_d1 = 17;
    c.pin_d2 = 18;
    c.pin_d3 = 16;
    c.pin_d4 = 14;
    c.pin_d5 = 12;
    c.pin_d6 = 11;
    c.pin_d7 = 48;
    c.pin_vsync = 38;
    c.pin_href = 47;
    c.pin_pclk = 13;
    c.xclk_freq_hz = 20000000;
    c.ledc_timer = LEDC_TIMER_0;
    c.ledc_channel = LEDC_CHANNEL_0;
    c.pixel_format = PIXFORMAT_JPEG;
    c.frame_size = FRAMESIZE_QVGA;
    c.jpeg_quality = 12;
    c.fb_count = 1;
    c.fb_location = CAMERA_FB_IN_PSRAM;
    c.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
    const esp_err_t r = esp_camera_init(&c);
    if (r != ESP_OK) ESP_LOGE(TAG, "Camera init failed: %s", esp_err_to_name(r));
    g_ready = (r == ESP_OK);
    return g_ready;
}

bool feat_sense_camera_ready() { return g_ready; }

esp_err_t feat_sense_camera_snapshot_handler(httpd_req_t *req) {
    camera_fb_t *fb = g_ready ? esp_camera_fb_get() : nullptr;
    if (fb == nullptr) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        return httpd_resp_sendstr(req, "Camera capture unavailable\n");
    }
    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    const esp_err_t r = httpd_resp_send(req, reinterpret_cast<const char *>(fb->buf), static_cast<ssize_t>(fb->len));
    esp_camera_fb_return(fb);
    return r;
}
