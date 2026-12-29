#pragma once

#include "esp_err.h"
#include "ui.h"

// All calls are from the UI task. The shared HTTPS worker runs separately.
// START_QR owns the QR until STOP_QR, network change, expiry or submission.
// An error sends the UI back to API_KEYS. Only SAVE_KEY can persist a key.
esp_err_t p4_phone_start(ui_t *ui);
void p4_phone_cancel(ui_t *ui);
void p4_phone_poll(ui_t *ui, uint32_t now_ms);
