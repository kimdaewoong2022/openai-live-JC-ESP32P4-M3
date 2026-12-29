#include "live_esp32.h"

// Only retain the SDK code paths in the ELF. There is no audio or network device.
static esp_err_t no_audio(void *ctx) { return ESP_ERR_NOT_SUPPORTED; }
static void close_audio(void *ctx) {}
static esp_err_t read_pcm(void *ctx, int16_t *pcm, size_t count) { return ESP_ERR_NOT_SUPPORTED; }
static esp_err_t write_pcm(void *ctx, const int16_t *pcm, size_t count) { return ESP_ERR_NOT_SUPPORTED; }

void app_main(void)
{
    static const live_esp32_config_t config = {
        .api_key = "",
        .audio_open = no_audio, .audio_close = close_audio,
        .read = read_pcm, .write = write_pcm,
    };
    (void)live_esp32_init(&config);
}
