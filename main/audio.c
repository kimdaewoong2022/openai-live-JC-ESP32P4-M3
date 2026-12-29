// JC-ESP32P4-M3-DEV only. No flash, network or persistent PCM capture.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "bus.h"

#define TRY(expr) do { \
    esp_err_t status = (expr); \
    if (status != ESP_OK) { \
        printf("ERROR line=%d status=%s\n", __LINE__, esp_err_to_name(status)); \
        return status; \
    } \
} while (0)
enum { RATE = 24000, N = 240, PA = 11, BINS = 5 };
static const int frequencies[BINS] = {900, 1500, 2100, 1200, 1800};
static i2s_chan_handle_t tx, rx;
static bool tx_on, rx_on;
static float table[BINS][N], quadrature[BINS][N];

static esp_err_t start_i2s(void)
{
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel.dma_frame_num = N;
    channel.dma_desc_num = 4;
    channel.auto_clear = true;
    TRY(i2s_new_channel(&channel, &tx, &rx));
    i2s_std_config_t config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                       I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {.mclk = 13, .bclk = 12, .ws = 10, .dout = 9, .din = 48},
    };
    TRY(i2s_channel_init_std_mode(tx, &config));
    TRY(i2s_channel_init_std_mode(rx, &config));
    TRY(i2s_channel_enable(tx));
    tx_on = true;
    TRY(i2s_channel_enable(rx));
    rx_on = true;
    return ESP_OK;
}

static esp_err_t setup_audio(void)
{
    // ES8311 slave, MCLK=256*Fs, I2S 16-bit. Analog differential input,
    // ADC on left, no internal DAC reference or digital loopback.
    const uint8_t sequence[][2] = {
        {0x00,0x1f}, {0x00,0x00}, {0x0d,0xfa}, {0x44,0x08}, {0x44,0x08},
        {0x01,0x30}, {0x02,0}, {0x03,0x10}, {0x04,0x10}, {0x05,0},
        {0x06,3}, {0x07,0}, {0x08,0xff}, {0x0b,0}, {0x0c,0},
        {0x10,0x1f}, {0x11,0x7f}, {0x00,0x80}, {0x01,0x3f}, {0x13,0x10},
        {0x1b,0x0a}, {0x1c,0x6a}, {0x09,0x0c}, {0x0a,0x0c},
        {0x17,0xbf}, {0x0e,0x02}, {0x12,0}, {0x14,0x1a}, {0x0d,0x01},
        {0x15,0x40}, {0x16,4}, {0x31,0}, {0x32,0xaf}, {0x37,0x08},
        {0x45,0}, {0x44,0x08}
    };
    for (unsigned i = 0; i < sizeof(sequence) / sizeof(sequence[0]); ++i) {
        TRY(write_codec(sequence[i][0], sequence[i][1]));
        if (i < 3) vTaskDelay(pdMS_TO_TICKS(20));
    }
    uint8_t route, dac, adc;
    TRY(read_codec(0x44, &route));
    TRY(read_codec(0x32, &dac));
    TRY(read_codec(0x16, &adc));
    printf("I2S rate=%d bits=16 route=0x%02x dac=0x%02x gain=0x%02x\n", RATE, route, dac, adc);
    return route == 8 && dac == 0xaf && adc == 4 ? ESP_OK : ESP_FAIL;
}

// One frame is 10 ms and contains an integer number of cycles for all bins.
// Keep only RMS levels and frequency magnitudes, never send raw audio to USB.
typedef struct {
    float energy[2], bin[BINS], reference[BINS];
    unsigned peak, clipped, frames;
} stats_t;

static void measure(stats_t *s, const int16_t *in)
{
    float mean[2] = {0};
    for (int i = 0; i < 2*N; i++) mean[i&1] += in[i] / (float)N;
    for (int i = 0; i < 2*N; i++) {
        float sample = in[i] - mean[i&1];
        s->energy[i&1] += sample * sample / N;
        if (!(i&1)) {
            unsigned magnitude = abs(in[i]);
            if (magnitude > s->peak) s->peak = magnitude;
            if (magnitude > 32700) s->clipped++;
        }
    }
    for (int k = 0; k < BINS; k++) {
        float a = 0, b = 0, c = 0, d = 0;
        for (int i = 0; i < N; i++) {
            a += in[2*i] * table[k][i];
            b += in[2*i] * quadrature[k][i];
            c += in[2*i+1] * table[k][i];
            d += in[2*i+1] * quadrature[k][i];
        }
        s->bin[k] += (a*a + b*b) * (2.0f / (N*N));
        s->reference[k] += (c*c + d*d) * (2.0f / (N*N));
    }
    s->frames++;
}

static esp_err_t stream(int tone, int frames, int skip, stats_t *stats)
{
    int16_t out[2*N], in[2*N];
    for (int f = 0; f < frames; f++) {
        for (int i = 0; i < N; i++) {
            float ramp = f == 0 ? i/(float)N : (f == frames-1 ? (N-i)/(float)N : 1);
            int16_t v = tone < 0 ? 0 : (int16_t)(2600 * ramp * table[tone][i]);
            out[2*i] = out[2*i+1] = v;
        }
        size_t written, read;
        TRY(i2s_channel_write(tx, out, sizeof(out), &written, 200));
        TRY(i2s_channel_read(rx, in, sizeof(in), &read, 200));
        if (written != sizeof(out) || read != sizeof(in)) return ESP_ERR_INVALID_SIZE;
        if (stats && f >= skip && f < frames-1) measure(stats, in);
    }
    return ESP_OK;
}

static unsigned level(const stats_t *s, float power)
{
    return (unsigned)(sqrtf(power / s->frames) * 10 + 0.5f);
}

static void report(const char *phase, int hz, const stats_t *s)
{
    printf("%s test=%d frames=%u rms_x10=%u right_x10=%u peak=%u clip=%u bins_x10=",
           phase, hz, s->frames, level(s,s->energy[0]), level(s,s->energy[1]), s->peak, s->clipped);
    for (int i = 0; i < BINS; i++)
        printf("%s%u", i ? "," : "", level(s,s->bin[i]));
    puts("");
}

static esp_err_t test_audio(void)
{
    for (int k = 0; k < BINS; k++)
        for (int i = 0; i < N; i++) {
            float phase = 6.28318530718f * frequencies[k] * i / RATE;
            table[k][i] = sinf(phase);
            quadrature[k][i] = cosf(phase);
        }
    printf("I2S dma_free=%u largest=%u heap_ok=%d\n",
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA),
           heap_caps_check_integrity_all(true));
    TRY(start_i2s());
    TRY(setup_audio());
    TRY(stream(-1, 45, 0, NULL));
    puts("BINS Hz=900,1500,2100,1200,1800");
    stats_t quiet = {0};
    TRY(stream(-1, 40, 10, &quiet));
    report("QUIET", 0, &quiet);
    puts("REFERENCE_WINDOW");
    fflush(stdout);
    for (int i = 0; i < 10; i++) {
        stats_t ref = {0};
        TRY(stream(-1, 20, 0, &ref));
        report("REF", i, &ref);
    }
    // ES8311 0x14 bit 4 selects MIC1P/N. Keep both gains fixed while
    // alternating the analog source. Discard 200 ms after switching.
    for (int i = 0; i < 6; i++) {
        stats_t mic = {0};
        TRY(write_codec(0x14, i % 2 ? 0x1a : 0x0a));
        TRY(stream(-1, 50, 20, &mic));
        report(i % 2 ? "MIC_ON" : "MIC_OFF", i/2, &mic);
    }
    // Keep the ADC on L, route the DAC input to R as an independent
    // digital check that each stimulus actually reached the codec.
    TRY(write_codec(0x44, 0x58));
    uint8_t route;
    TRY(read_codec(0x44, &route));
    if (route != 0x58) return ESP_FAIL;
    puts("ROUTE left=MIC1 right=DAC_R");
    stats_t tones[2][3] = {0};
    for (int enabled = 0; enabled <= 1; enabled++) {
        TRY(gpio_set_level(PA, enabled));
        TRY(stream(-1, 20, 0, NULL));
        for (int k = 0; k < 3; k++) {
            TRY(stream(k, 26, 13, &tones[enabled][k]));
            TRY(stream(-1, 12, 0, NULL));
        }
    }
    TRY(gpio_set_level(PA, 0));
    int refs = 0;
    for (int k = 0; k < 3; k++) {
        report("PA_OFF", frequencies[k], &tones[0][k]);
        report("PA_ON", frequencies[k], &tones[1][k]);
        unsigned off = level(&tones[0][k],tones[0][k].reference[k]);
        unsigned on = level(&tones[1][k],tones[1][k].reference[k]);
        printf("DAC_REF hz=%d off_x10=%u on_x10=%u\n", frequencies[k], off, on);
        for (int en = 0; en < 2; en++) {
            const stats_t *s = &tones[en][k];
            if (s->energy[1] > 10000.0f*s->frames && s->reference[k] > 0.95f*s->energy[1]) refs++;
        }
    }
    printf("DIGITAL checks=%d/6 heap_ok=%d\n", refs, heap_caps_check_integrity_all(true));
    return refs == 6 && heap_caps_check_integrity_all(true) ? ESP_OK : ESP_FAIL;
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(350));
    puts("P4_AUDIO board=JC-ESP32P4-M3-DEV");
    esp_err_t err = identify_codec();
    if (err == ESP_OK) {
        err = gpio_set_level(PA, 0);
        if (!err) err = gpio_set_direction(PA, GPIO_MODE_OUTPUT);
        if (!err) err = test_audio();
        gpio_set_level(PA, 0);
        write_codec(0x31, 0x60);
        write_codec(0x0d, 0xfa);
        write_codec(0x00, 0x1f);
        if (tx_on) i2s_channel_disable(tx);
        if (rx_on) i2s_channel_disable(rx);
    }
    printf("AUDIO_IO status=%s\n", esp_err_to_name(err));
    puts(err == ESP_OK ? "LIVE_AUDIO_PASS" : "LIVE_AUDIO_FAIL");
    fflush(stdout);
    for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
}
