#pragma once
#include "settings.h"
#include <stdbool.h>

void screen_init(live_settings_t *current, bool *stored, unsigned *volume, bool sdk);
void screen_sync(bool wrote_settings);
bool screen_ready(void);
bool screen_touch(void);
bool screen_busy(void);
unsigned screen_page(void);
unsigned screen_taps(void);
unsigned screen_language(void);
void screen_poll(void);
void screen_motion_stats(void);
void screen_perf_stats(void);
bool screen_motion_set(bool enabled);
