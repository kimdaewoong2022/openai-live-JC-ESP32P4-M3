#pragma once
#include "driver/i2c_master.h"
#if !CONFIG_IDF_TARGET_ESP32P4 || !CONFIG_APP_BUILD_TYPE_PURE_RAM_APP || !CONFIG_ESP32P4_SELECTS_REV_LESS_V3
#error "These tests require a pre-v3 ESP32-P4 pure RAM build"
#endif
esp_err_t identify_codec(void);
esp_err_t write_codec(uint8_t reg, uint8_t value);
esp_err_t read_codec(uint8_t reg, uint8_t *value);
