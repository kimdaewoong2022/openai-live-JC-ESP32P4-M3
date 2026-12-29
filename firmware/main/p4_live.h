#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Call from the control task, including p4_live_poll() on each loop iteration.
esp_err_t p4_live_init(void);
esp_err_t p4_live_set_key(const char *key);  // Empty or NULL clears the RAM key while idle.
// Select a language.h index while idle, including before init. Defaults to Korean.
bool p4_live_set_language(unsigned language);
esp_err_t p4_live_start(void);
void p4_live_stop(void);
void p4_live_mute(bool mute);
bool p4_live_muted(void);
// Consume and clear per-interval 0..255 peaks. Speaker is before the volume slider.
void p4_live_levels(unsigned *mic, unsigned *speaker);
bool p4_live_ending(void);
const char *p4_live_result(void);
bool p4_live_active(void);  // Includes startup, shutdown and local peer test.
bool p4_live_has_key(void);
void p4_live_poll(void);
esp_err_t p4_live_check(void);  // Offline peer lifecycle test, waits up to 15 seconds.
esp_err_t p4_live_playtest(unsigned hold, bool baseline, unsigned loss);
bool p4_live_testing(void);
void p4_live_health(void);

#ifdef __cplusplus
}
#endif
