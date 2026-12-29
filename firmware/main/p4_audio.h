#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Live SDK callbacks. Open and close from the controller task. The SDK joins
// the independent reader/writer before calling close, even on a failed start.
esp_err_t p4_audio_open(void *ctx);
void p4_audio_close(void *ctx);
esp_err_t p4_audio_read(void *ctx, int16_t *pcm, size_t count);
esp_err_t p4_audio_write(void *ctx, const int16_t *pcm, size_t count);
// TX-only diagnostic. Submit count mono samples of silence with normal DMA pacing.
esp_err_t p4_audio_silence(void *ctx, size_t count);
// Cumulative TX empty events since open. Use differences after playback starts.
uint32_t p4_audio_starvations(void *ctx);
void p4_volume(unsigned percent);

// Explicit, offline acoustic check. Requires the device to be idle.
esp_err_t p4_audio_test(void);

#ifdef __cplusplus
}
#endif
