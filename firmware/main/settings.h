#pragma once
#include "esp_err.h"

typedef struct {
    char ssid[33];
    char password[65];
    char key[512];
} live_settings_t;

// Call from the control task, never while a Live session is running.
// Save on user confirmation. Either the SSID/password pair or the API key
// may be empty. To remove the last credential use settings_erase().
esp_err_t settings_load(live_settings_t *out);
esp_err_t settings_save(const live_settings_t *in);
esp_err_t settings_erase(void);
