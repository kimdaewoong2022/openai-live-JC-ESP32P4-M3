// GUITION JC-ESP32P4-M3-DEV, ES8311 + NS4150, ESP-IDF 5.5.
// Left I2S slot carries MIC1, right carries a digital DAC reference. Only
// microphone samples reach the encoder. Playback is duplicated into both slots.
#include "p4_audio.h"
#include "p4_bus.h"

#include <math.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

enum {
    RATE = 24000, FRAME = 240, DESCRIPTORS = 4, MAX_SAMPLES = RATE / 2,
    PA = 11, CODEC_ADDR = 0x18, DEFAULT_VOLUME = 35, IO_BUDGET_US = 750000,
};

#define TRY(expr) do { esp_err_t rc_ = (expr); if (rc_ != ESP_OK) return rc_; } while (0)

static atomic_uint volume = DEFAULT_VOLUME;
static _Atomic(TaskHandle_t) owner;
static atomic_bool running;
static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t codec;
static i2s_chan_handle_t tx, rx;
static bool tx_on, rx_on, identified;
static unsigned echo_tail;
static int mic_gain;

// IDF queues DESCRIPTORS - 1 completed TX buffers for refill. If the queue
// overflows, DMA has caught up with the writer and will reuse cleared data.
// Count 10 ms buffer events. The SDK ignores the initial silent priming time.
static DRAM_ATTR portMUX_TYPE tx_lock = portMUX_INITIALIZER_UNLOCKED;
static DRAM_ATTR uint32_t tx_empty_count;

static bool IRAM_ATTR tx_empty(i2s_chan_handle_t chan, i2s_event_data_t *event, void *ctx)
{
    (void)chan;
    (void)event;
    (void)ctx;
    portENTER_CRITICAL_ISR(&tx_lock);
    ++tx_empty_count;
    portEXIT_CRITICAL_ISR(&tx_lock);
    return false;
}

uint32_t p4_audio_starvations(void *ctx)
{
    (void)ctx;
    portENTER_CRITICAL(&tx_lock);
    uint32_t count = tx_empty_count;
    portEXIT_CRITICAL(&tx_lock);
    return count;
}

void p4_volume(unsigned percent)
{
    atomic_store(&volume, percent > 100 ? 100 : percent);
}

static esp_err_t write_reg(uint8_t reg, uint8_t value)
{
    const uint8_t bytes[] = {reg, value};
    return i2c_master_transmit(codec, bytes, sizeof(bytes), 50);
}

static esp_err_t expect_reg(uint8_t reg, uint8_t value)
{
    uint8_t actual;
    TRY(i2c_master_transmit_receive(codec, &reg, 1, &actual, 1, 50));
    return actual == value ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

static esp_err_t start_hw(void)
{
    bus = p4_shared_bus();
    if (!bus) return ESP_ERR_INVALID_STATE;
    TRY(i2c_master_probe(bus, CODEC_ADDR, 50));
    const i2c_device_config_t device = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = CODEC_ADDR,
        .scl_speed_hz = 100000,
    };
    TRY(i2c_master_bus_add_device(bus, &device, &codec));
    TRY(expect_reg(0xfd, 0x83));
    TRY(expect_reg(0xfe, 0x11));
    identified = true;
    TRY(gpio_set_level(PA, 0));
    TRY(gpio_set_direction(PA, GPIO_MODE_OUTPUT));

    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel.dma_frame_num = FRAME;
    channel.dma_desc_num = DESCRIPTORS;
    channel.auto_clear_after_cb = true;
    TRY(i2s_new_channel(&channel, &tx, &rx));
    const i2s_std_config_t config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                       I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {.mclk = 13, .bclk = 12, .ws = 10, .dout = 9, .din = 48},
    };
    TRY(i2s_channel_init_std_mode(tx, &config));
    TRY(i2s_channel_init_std_mode(rx, &config));
    portENTER_CRITICAL(&tx_lock);
    tx_empty_count = 0;
    portEXIT_CRITICAL(&tx_lock);
    const i2s_event_callbacks_t events = {.on_send_q_ovf = tx_empty};
    TRY(i2s_channel_register_event_callback(tx, &events, NULL));
    TRY(i2s_channel_enable(tx));
    tx_on = true;
    TRY(i2s_channel_enable(rx));
    rx_on = true;

    // Settings verified by the RAM diagnostic in ../../main/audio.c.
    // MCLK = 256*Fs, codec in slave mode, 16-bit Philips format, DAC -8 dB.
    static const uint8_t setup[][2] = {
        {0x00,0x1f}, {0x00,0x00}, {0x0d,0xfa}, {0x44,0x08}, {0x44,0x08},
        {0x01,0x30}, {0x02,0}, {0x03,0x10}, {0x04,0x10}, {0x05,0},
        {0x06,3}, {0x07,0}, {0x08,0xff}, {0x0b,0}, {0x0c,0},
        {0x10,0x1f}, {0x11,0x7f}, {0x00,0x80}, {0x01,0x3f}, {0x13,0x10},
        {0x1b,0x0a}, {0x1c,0x6a}, {0x09,0x0c}, {0x0a,0x0c},
        {0x17,0xbf}, {0x0e,0x02}, {0x12,0}, {0x14,0x1a}, {0x0d,0x01},
        {0x15,0x40}, {0x16,4}, {0x31,0}, {0x32,0xaf}, {0x37,0x08},
        {0x45,0}, {0x44,0x58}
    };
    for (unsigned i = 0; i < sizeof(setup)/sizeof(setup[0]); ++i) {
        TRY(write_reg(setup[i][0], setup[i][1]));
        if (i < 3) vTaskDelay(pdMS_TO_TICKS(20));
    }
    TRY(expect_reg(0x44, 0x58));
    TRY(expect_reg(0x32, 0xaf));
    TRY(expect_reg(0x16, 4));
    vTaskDelay(pdMS_TO_TICKS(100));
    return ESP_OK;
}

static void release_hw(void)
{
    atomic_store(&running, false);
    if (identified) {
        gpio_set_level(PA, 0);
        write_reg(0x31, 0x60);
        write_reg(0x0d, 0xfa);
        write_reg(0x00, 0x1f);
        identified = false;
    }
    if (rx_on) i2s_channel_disable(rx);
    if (tx_on) i2s_channel_disable(tx);
    if (rx) i2s_del_channel(rx);
    if (tx) i2s_del_channel(tx);
    rx_on = tx_on = false;
    tx = rx = NULL;
    if (codec) i2c_master_bus_rm_device(codec);
    codec = NULL;
    bus = NULL;
    atomic_store(&owner, NULL);
}

static esp_err_t claim_hw(bool live)
{
    TaskHandle_t empty = NULL;
    if (!atomic_compare_exchange_strong(&owner, &empty, xTaskGetCurrentTaskHandle()))
        return ESP_ERR_INVALID_STATE;
    esp_err_t rc = start_hw();
    if (rc == ESP_OK && live) rc = gpio_set_level(PA, 1);
    if (rc != ESP_OK) {
        release_hw();
        return rc;
    }
    echo_tail = 0;
    mic_gain = 0;
    atomic_store(&running, live);
    return ESP_OK;
}

esp_err_t p4_audio_open(void *ctx)
{
    (void)ctx;
    return claim_hw(true);
}

void p4_audio_close(void *ctx)
{
    (void)ctx;
    if (atomic_load(&owner) != xTaskGetCurrentTaskHandle()) return;
    // SDK has joined both audio tasks. Let the last samples clear the ring.
    if (tx_on) vTaskDelay(pdMS_TO_TICKS(10 * (DESCRIPTORS + 1)));
    release_hw();
}

static esp_err_t read_stereo(int16_t *buf, size_t n)
{
    size_t bytes, requested = 2 * n * sizeof(*buf);
    TRY(i2s_channel_read(rx, buf, requested, &bytes, 80));
    return bytes == requested ? ESP_OK : ESP_ERR_INVALID_SIZE;
}

static esp_err_t write_stereo(const int16_t *buf, size_t n)
{
    size_t bytes, requested = 2 * n * sizeof(*buf);
    TRY(i2s_channel_write(tx, buf, requested, &bytes, 80));
    return bytes == requested ? ESP_OK : ESP_ERR_INVALID_SIZE;
}

esp_err_t p4_audio_read(void *ctx, int16_t *pcm, size_t count)
{
    (void)ctx;
    if (!pcm || !count || count > MAX_SAMPLES) return ESP_ERR_INVALID_ARG;
    if (!atomic_load(&running)) return ESP_ERR_INVALID_STATE;
    const int64_t deadline = esp_timer_get_time() + IO_BUDGET_US;
    const bool diagnostic = atomic_load(&owner) == xTaskGetCurrentTaskHandle();
    int16_t stereo[2 * FRAME];
    while (count) {
        if (esp_timer_get_time() >= deadline) return ESP_ERR_TIMEOUT;
        size_t n = count < FRAME ? count : FRAME;
        TRY(read_stereo(stereo, n));
        // Duck microphone gain while the far end speaks. This simple gate
        // uses the clock-synchronous DAC reference, not the time of enqueue.
        // Leave the SDK's local single-task measurement unprocessed.
        unsigned sum = 0;
        for (size_t i = 0; i < n; ++i) sum += abs(stereo[2*i+1]);
        if (sum > 90 * n) echo_tail = RATE / 10;
        int target = echo_tail ? 32 : 768; // Q8, 1/8x during playback, 3x idle
        for (size_t i = 0; i < n; ++i) {
            if (mic_gain > target) mic_gain -= 8;
            else if (mic_gain < target) mic_gain += 1;
            int v = stereo[2*i];
            if (!diagnostic) v = v * mic_gain / 256;
            *pcm++ = v > INT16_MAX ? INT16_MAX : v < INT16_MIN ? INT16_MIN : v;
        }
        echo_tail = echo_tail > n ? echo_tail - n : 0;
        count -= n;
    }
    return ESP_OK;
}

// Only the explicit silent diagnostic passes NULL to this internal writer.
static esp_err_t write_pcm(const int16_t *pcm, size_t count)
{
    if (!count || count > MAX_SAMPLES) return ESP_ERR_INVALID_ARG;
    if (!atomic_load(&running)) return ESP_ERR_INVALID_STATE;
    const int64_t deadline = esp_timer_get_time() + IO_BUDGET_US;
    int16_t stereo[2 * FRAME];
    if (!pcm) memset(stereo, 0, sizeof(stereo));
    while (count) {
        if (esp_timer_get_time() >= deadline) return ESP_ERR_TIMEOUT;
        size_t n = count < FRAME ? count : FRAME;
        if (pcm) {
            int gain = atomic_load(&volume);
            for (size_t i = 0; i < n; ++i) {
                int16_t sample = (int32_t)*pcm++ * gain / 100;
                stereo[2*i] = stereo[2*i+1] = sample;
            }
        }
        TRY(write_stereo(stereo, n));
        count -= n;
    }
    return ESP_OK;
}

esp_err_t p4_audio_write(void *ctx, const int16_t *pcm, size_t count)
{
    (void)ctx;
    return pcm ? write_pcm(pcm, count) : ESP_ERR_INVALID_ARG;
}

esp_err_t p4_audio_silence(void *ctx, size_t count)
{
    (void)ctx;
    return write_pcm(NULL, count);
}

// Each 10 ms window spans an integer number of cycles. A Goertzel bin
// distinguishes a tone from unrelated room noise without retaining a recording.
static float tone_power(const int16_t *channel, float coeff)
{
    float a = 0, b = 0;
    for (unsigned i = 0; i < FRAME; ++i) {
        float y = channel[2*i] + coeff*a - b;
        b = a;
        a = y;
    }
    return fmaxf(0, (a*a + b*b - coeff*a*b) * (2.0f / (FRAME*FRAME)));
}

typedef struct {
    float mic, total;
    bool digital;
} measurement_t;

typedef struct {
    measurement_t tone[2][3];
    unsigned peak, clipped;
} test_t;

static esp_err_t measure(test_t *test)
{
    static const unsigned hz[] = {900, 1500, 2100};
    int16_t out[2*FRAME] = {0}, in[2*FRAME];
    const unsigned gain = atomic_load(&volume);
    const float amplitude = gain >= DEFAULT_VOLUME ? 2600 : 2600.0f * gain / DEFAULT_VOLUME;
    for (int enabled = 0; enabled <= 1; enabled++) {
        TRY(gpio_set_level(PA, enabled));
        for (int i = 0; i < 20; i++) {
            TRY(write_stereo(out, FRAME));
            TRY(read_stereo(in, FRAME));
        }
        for (int k = 0; k < 3; ++k) {
            measurement_t *m = &test->tone[enabled][k];
            const float omega = 6.28318530718f * hz[k] / RATE;
            const float coeff = 2.0f * cosf(omega);
            float ref = 0, ref_total = 0;
            for (int f = 0; f < 38; f++) {
                for (int i = 0; i < FRAME; ++i) {
                    float ramp = f == 0 ? (float)i/FRAME : f == 25 ? (float)(FRAME-i)/FRAME : 1;
                    int16_t v = f < 26 ? (int16_t)(amplitude * ramp * sinf(omega*i)) : 0;
                    out[2*i] = out[2*i+1] = v;
                }
                TRY(write_stereo(out, FRAME));
                TRY(read_stereo(in, FRAME));
                if (f < 13 || f >= 25) continue;
                m->mic += tone_power(in, coeff);
                ref += tone_power(in+1, coeff);
                for (int i = 0; i < FRAME; ++i) {
                    float l = in[2*i], r = in[2*i+1];
                    ref_total += r*r / FRAME;
                    m->total += l*l / FRAME;
                    unsigned level = abs(in[2*i]);
                    if (level > test->peak) test->peak = level;
                    if (level > 32700) test->clipped++;
                }
            }
            m->digital = ref > 0.95f * ref_total && ref_total > 12 * 100;
            m->mic /= 12;
            m->total /= 12;
        }
    }
    return ESP_OK;
}

esp_err_t p4_audio_test(void)
{
    test_t t = {0};
    esp_err_t rc = claim_hw(false);
    if (rc == ESP_OK) {
        rc = measure(&t);
        release_hw();
    }
    int digital = 0, hits = 0;
    unsigned level[2][3];
    for (int k = 0; k < 3; ++k) {
        for (int en = 0; en < 2; ++en) {
            const measurement_t *m = &t.tone[en][k];
            level[en][k] = (unsigned)(sqrtf(m->mic)*10 + 0.5f);
            digital += m->digital;
        }
        const measurement_t *on = &t.tone[1][k];
        // Require a 12 dB rise at the correct frequency and reject broadband noise.
        if (on->digital && on->mic > 16 * (t.tone[0][k].mic + 1) &&
                on->mic > 0.25f * on->total && on->mic > 100) hits++;
    }
    printf("P4 TEST io=%d digital=%d matches=%d off=%u,%u,%u on=%u,%u,%u peak=%u clipped=%u err=%d\n",
           rc == ESP_OK, digital, hits, level[0][0], level[0][1], level[0][2],
           level[1][0], level[1][1], level[1][2], t.peak, t.clipped, (int)rc);
    fflush(stdout);
    if (rc != ESP_OK) return rc;
    return digital == 6 && hits >= 2 ? ESP_OK : ESP_FAIL;
}
