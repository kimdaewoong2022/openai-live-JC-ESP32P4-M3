#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

// Call on one task. Touch reports a held finger until release. The caller
// owns the full-screen RGB565 source and may reuse it when draw returns.
esp_err_t p4_panel_init(void);
unsigned p4_panel_width(void);
unsigned p4_panel_height(void);
esp_err_t p4_panel_draw(const uint16_t *pixels);
// pixels is the full current image. Only rows [top, bottom) have changed.
// Optional frames return ESP_ERR_NOT_FINISHED while the last swap is pending.
// A skipped frame's dirty rows are carried forward to the next submission.
esp_err_t p4_panel_draw_rows(const uint16_t *pixels, int top, int bottom, bool optional);
// Optional updates only. tiles[y] bit i covers x = 32*i through 32*i+31.
// The 800 masks are consumed synchronously even when the swap is deferred.
esp_err_t p4_panel_draw_tiles(const uint16_t *pixels, const uint16_t *tiles);
bool p4_panel_touch_ready(void);
bool p4_panel_touch(int *x, int *y);
