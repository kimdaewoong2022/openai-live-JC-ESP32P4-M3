#pragma once
#include "esp_err.h"
#include <stdint.h>

typedef struct {
    char ssid[33];
    char password[65];
    char key[512];
    uint8_t language;
} live_settings_t;

// Call from the control task, never while a Live session is running.
// Language can be saved without credentials. Erase a fully empty default profile.
esp_err_t settings_load(live_settings_t *out);
esp_err_t settings_save(const live_settings_t *in);
esp_err_t settings_erase(void);
