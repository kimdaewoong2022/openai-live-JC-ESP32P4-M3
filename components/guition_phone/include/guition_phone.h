#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "guition_phone_types.h"

#ifdef __cplusplus
extern "C" {
#endif

// Starts a five-minute local HTTPS session asynchronously on the Wi-Fi STA.
// Cancel when leaving setup or losing network connectivity.
esp_err_t guition_phone_start(void);
void guition_phone_cancel(void);

// Pass a zeroed snapshot initially. Returns true only when the view changed.
bool guition_phone_snapshot(guition_phone_t *out);

// Consume once after PHONE_PENDING. The caller owns the returned key and must
// obtain physical confirmation before saving, and erase it on all exit paths.
bool guition_phone_take(char out[512]);

#ifdef __cplusplus
}
#endif
