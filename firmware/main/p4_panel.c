// JC-ESP32P4-M3, 480x800 portrait variant. Timing and panel-specific
// register values are from this unit's backed-up factory configuration.
#include "p4_panel.h"
#include "p4_bus.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_attr.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_ldo_regulator.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

enum {
    WIDTH = 480, HEIGHT = 800, LCD_RST = 5, LCD_BL = 23,
    GT_ID = 0x8140, GT_SIZE = 0x8048, GT_REPORT = 0x814e,
};
#define TRY(op) do { esp_err_t e_ = (op); if (e_ != ESP_OK) return e_; } while (0)

static esp_ldo_channel_handle_t dsi_power;
static esp_lcd_panel_handle_t dpi;
static void *frame[2];
static atomic_uint completed;
static unsigned last_submit, back = 1;
static bool running, lit;
// One 64-byte RGB565 cache line per bit. Allocate these once, after the
// scheduler has reclaimed startup RAM. No per-frame allocations.
enum { TILE_WIDTH = 32, FULL_ROW = (1u << (WIDTH / TILE_WIDTH)) - 1 };
_Static_assert(WIDTH % TILE_WIDTH == 0 && WIDTH / TILE_WIDTH <= 16, "tile mask width");
typedef struct {
    int top, bottom;
    uint16_t bits[HEIGHT];
} damage_t;
static damage_t *previous, *pending;
static i2c_master_dev_handle_t gt;
static unsigned sensor_w, sensor_h, read_errors;

unsigned p4_panel_width(void) { return WIDTH; }
unsigned p4_panel_height(void) { return HEIGHT; }

// ST7701S DCS page select, polarity, gamma, gate timing and power rails.
// The two final commands require delays before enabling video mode.
typedef struct { uint8_t cmd, count, data[16]; } reg_t;
#define REG(addr, ...) {addr, sizeof((uint8_t[]){__VA_ARGS__}), {__VA_ARGS__}}
#define PAGE(n) REG(0xff, 0x77, 0x01, 0x00, 0x00, n)
static const reg_t sequence[] = {
    PAGE(0), REG(0x36, 0x00), REG(0x3a, 0x55),
    PAGE(0x13), REG(0xef, 0x08),
    PAGE(0x10),
    REG(0xc0, 0x63, 0x00), REG(0xc1, 0x0d, 0x02), REG(0xc2, 0x10, 0x08),
    REG(0xcc, 0x10),
    REG(0xb0, 0x80,0x09,0x53,0x0c,0xd0,0x07,0x0c,0x09,0x09,0x28,0x06,0xd4,0x13,0x69,0x2b,0x71),
    REG(0xb1, 0x80,0x94,0x5a,0x10,0xd3,0x06,0x0a,0x08,0x08,0x25,0x03,0xd3,0x12,0x66,0x6a,0x0d),
    PAGE(0x11),
    REG(0xb0, 0x5d), REG(0xb1, 0x58), REG(0xb2, 0x87), REG(0xb3, 0x80),
    REG(0xb5, 0x4e), REG(0xb7, 0x85), REG(0xb8, 0x21), REG(0xb9, 0x10, 0x1f),
    REG(0xbb, 0x03), REG(0xbc, 0x00), REG(0xc1, 0x78), REG(0xc2, 0x78),
    REG(0xd0, 0x88), REG(0xe0, 0x00, 0x3a, 0x02),
    REG(0xe1, 0x04,0xa0,0x00,0xa0,0x05,0xa0,0x00,0xa0,0x00,0x40,0x40),
    REG(0xe2, 0x30,0x00,0x40,0x40,0x32,0xa0,0x00,0xa0,0x00,0xa0,0x00,0xa0,0x00),
    REG(0xe3, 0x00,0x00,0x33,0x33), REG(0xe4, 0x44,0x44),
    REG(0xe5, 0x09,0x2e,0xa0,0xa0,0x0b,0x30,0xa0,0xa0,0x05,0x2a,0xa0,0xa0,0x07,0x2c,0xa0,0xa0),
    REG(0xe6, 0x00,0x00,0x33,0x33), REG(0xe7, 0x44,0x44),
    REG(0xe8, 0x08,0x2d,0xa0,0xa0,0x0a,0x2f,0xa0,0xa0,0x04,0x29,0xa0,0xa0,0x06,0x2b,0xa0,0xa0),
    REG(0xeb, 0x00,0x00,0x4e,0x4e,0x00,0x00,0x00), REG(0xec, 0x08,0x01),
    REG(0xed, 0xb0,0x2b,0x98,0xa4,0x56,0x7f,0xff,0xff,0xff,0xff,0xf7,0x65,0x4a,0x89,0xb2,0x0b),
    REG(0xef, 0x08,0x08,0x08,0x45,0x3f,0x54),
    PAGE(0), REG(0x11, 0x00), REG(0x29, 0x00),
};

static esp_err_t start_panel(esp_lcd_panel_io_handle_t io)
{
    TRY(gpio_set_level(LCD_RST, 0));
    vTaskDelay(pdMS_TO_TICKS(10));
    TRY(gpio_set_level(LCD_RST, 1));
    vTaskDelay(pdMS_TO_TICKS(120));
    uint8_t id[3] = {0};
    TRY(esp_lcd_panel_io_rx_param(io, 0x04, id, sizeof(id)));
    printf("P4 PANEL id=%02x%02x%02x size=%dx%d\n", id[0], id[1], id[2], WIDTH, HEIGHT);
    for (size_t i = 0; i < sizeof(sequence)/sizeof(sequence[0]); ++i) {
        const reg_t *r = &sequence[i];
        TRY(esp_lcd_panel_io_tx_param(io, r->cmd, r->data, r->count));
        if (r->cmd == 0x11) vTaskDelay(pdMS_TO_TICKS(120));
        if (r->cmd == 0x29) vTaskDelay(pdMS_TO_TICKS(20));
    }
    return ESP_OK;
}

static esp_err_t gt_read(uint16_t reg, uint8_t *out, size_t n)
{
    uint8_t addr[2] = {reg >> 8, reg & 255};
    return i2c_master_transmit_receive(gt, addr, sizeof(addr), out, n, 20);
}

static unsigned le16(const uint8_t *p)
{
    return p[0] | ((unsigned)p[1] << 8);
}

static esp_err_t touch_init(void)
{
    // The board does not need a touch reset or interrupt pin. Leave address
    // selection and calibration unchanged and poll the Goodix ready bit.
    i2c_master_bus_handle_t bus = p4_shared_bus();
    if (!bus) return ESP_ERR_INVALID_STATE;
    const uint8_t addresses[] = {0x5d, 0x14};
    for (unsigned i = 0; i < sizeof(addresses); ++i) {
        const i2c_device_config_t dev = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = addresses[i],
            .scl_speed_hz = 400000,
        };
        if (i2c_master_probe(bus, dev.device_address, 25) != ESP_OK) continue;
        TRY(i2c_master_bus_add_device(bus, &dev, &gt));
        uint8_t id[4], size[4];
        if (gt_read(GT_ID, id, sizeof(id)) == ESP_OK && id[0] == '9' &&
            gt_read(GT_SIZE, size, sizeof(size)) == ESP_OK) {
            sensor_w = le16(size);
            sensor_h = le16(size+2);
            printf("P4 TOUCH addr=%02x id=%02x%02x%02x%02x size=%ux%u\n",
                   addresses[i], id[0], id[1], id[2], id[3], sensor_w, sensor_h);
            if (sensor_w >= 100 && sensor_h >= 100 && sensor_w < 4096 && sensor_h < 4096)
                return ESP_OK;
        }
        i2c_master_bus_rm_device(gt);
        gt = NULL;
    }
    return ESP_ERR_NOT_FOUND;
}

static bool IRAM_ATTR frame_complete(esp_lcd_panel_handle_t panel,
                                     esp_lcd_dpi_panel_event_data_t *data, void *ctx)
{
    atomic_fetch_add_explicit(&completed, 1, memory_order_relaxed);
    return false;
}

static esp_err_t await_frame(unsigned serial)
{
    int64_t deadline = esp_timer_get_time() + 80000;
    while (atomic_load(&completed) == serial) {
        if (esp_timer_get_time() >= deadline) return ESP_ERR_TIMEOUT;
        vTaskDelay(1);
    }
    return ESP_OK;
}

esp_err_t p4_panel_init(void)
{
    if (dsi_power) return ESP_ERR_INVALID_STATE;
    const gpio_config_t pins = {
        .pin_bit_mask = (1ULL << LCD_BL) | (1ULL << LCD_RST), .mode = GPIO_MODE_OUTPUT,
    };
    TRY(gpio_config(&pins));
    TRY(gpio_set_level(LCD_BL, 0));
    const esp_ldo_channel_config_t supply = {.chan_id = 3, .voltage_mv = 2500};
    TRY(esp_ldo_acquire_channel(&supply, &dsi_power));
    const esp_lcd_dsi_bus_config_t dsi = {
        .bus_id = 0, .num_data_lanes = 2, .lane_bit_rate_mbps = 750,
    };
    esp_lcd_dsi_bus_handle_t bus;
    TRY(esp_lcd_new_dsi_bus(&dsi, &bus));
    const esp_lcd_dbi_io_config_t dbi = {.lcd_cmd_bits = 8, .lcd_param_bits = 8};
    esp_lcd_panel_io_handle_t io;
    TRY(esp_lcd_new_panel_io_dbi(bus, &dbi, &io));
    const esp_lcd_dpi_panel_config_t mode = {
        .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT, .dpi_clock_freq_mhz = 34,
        .in_color_format = LCD_COLOR_FMT_RGB565, .num_fbs = 2,
        .video_timing = {
            .h_size = WIDTH, .v_size = HEIGHT,
            .hsync_pulse_width = 12, .hsync_back_porch = 42, .hsync_front_porch = 42,
            .vsync_pulse_width = 2, .vsync_back_porch = 8, .vsync_front_porch = 166,
        },
    };
    TRY(esp_lcd_new_panel_dpi(bus, &mode, &dpi));
    TRY(esp_lcd_dpi_panel_get_frame_buffer(dpi, 2, &frame[0], &frame[1]));
    const esp_lcd_dpi_panel_event_callbacks_t cb = {.on_frame_buf_complete = frame_complete};
    TRY(esp_lcd_dpi_panel_register_event_callbacks(dpi, &cb, NULL));
    TRY(start_panel(io));
    TRY(esp_lcd_panel_init(dpi));
    TRY(await_frame(0));
    pending = calloc(2, sizeof(*pending));
    if (!pending) return ESP_ERR_NO_MEM;
    previous = pending + 1;
    previous->top = pending->top = HEIGHT;
    running = true;
    const esp_err_t touch = touch_init();
    printf("P4 DISPLAY frames=%u touch_err=%d\n", atomic_load(&completed), (int)touch);
    return ESP_OK;
}

esp_err_t p4_panel_draw(const uint16_t *pixels)
{
    return p4_panel_draw_rows(pixels, 0, HEIGHT, false);
}

static inline unsigned dirty(int y)
{
    return (previous->bits[y] | pending->bits[y]) & FULL_ROW;
}

static void copy_changes(uint16_t *dst, const uint16_t *src, int top, int end)
{
    for (int y = top; y < end;) {
        unsigned bits = dirty(y);
        size_t row = (size_t)y * WIDTH;
        if (bits == FULL_ROW) {
            // Keep page changes and other full-width strips on a single memcpy.
            int start = y++;
            while (y < end && dirty(y) == FULL_ROW) ++y;
            memcpy(dst + row, src + row, (size_t)(y - start) * WIDTH * sizeof(*src));
            continue;
        }
        // Adding the lowest set bit carries through its contiguous run of
        // ones. Copy that span and clear the run without walking empty tiles.
        while (bits) {
            unsigned start = __builtin_ctz(bits);
            unsigned stop = __builtin_ctz(bits + (1u << start));
            size_t offset = row + start * TILE_WIDTH;
            memcpy(dst + offset, src + offset, (stop - start) * TILE_WIDTH * sizeof(*src));
            bits &= ~((1u << stop) - 1u);
        }
        ++y;
    }
}

static esp_err_t present(const uint16_t *pixels, bool optional)
{
    if (pending->bottom <= pending->top) return ESP_OK;
    // Never write the scanning buffer. The DMA ISR latches the new frame
    // before incrementing completed. The initial draw turns on the backlight.
    if (optional && (!lit || atomic_load(&completed) == last_submit))
        return ESP_ERR_NOT_FINISHED;
    TRY(await_frame(last_submit));
    // The back buffer is two submissions old. Repair both sets of changed
    // tiles from the newest source without reading the scanning buffer.
    int first = pending->top < previous->top ? pending->top : previous->top;
    int end = pending->bottom > previous->bottom ? pending->bottom : previous->bottom;
    uint16_t *dst = frame[back];
    copy_changes(dst, pixels, first, end);
    // IDF 5.5 DPI recognizes its own frame pointer, writes back the selected
    // rows and selects the entire frame for the next DMA cycle in one call.
    // One C2M fence avoids a separate cache critical section per short run.
    TRY(esp_lcd_panel_draw_bitmap(dpi, 0, first, WIDTH, end, dst + first * WIDTH));
    last_submit = atomic_load(&completed);
    back ^= 1;
    damage_t *old = previous;
    previous = pending;
    pending = old;
    memset(pending->bits, 0, sizeof(pending->bits));
    pending->top = HEIGHT;
    pending->bottom = 0;
    if (!lit) {
        TRY(await_frame(last_submit));
        TRY(gpio_set_level(LCD_BL, 1));
        lit = true;
    }
    return ESP_OK;
}

esp_err_t p4_panel_draw_rows(const uint16_t *pixels, int top, int bottom, bool optional)
{
    if (!running) return ESP_ERR_INVALID_STATE;
    if (!pixels || top < 0 || bottom > HEIGHT || top >= bottom) return ESP_ERR_INVALID_ARG;
    if (!lit) { top = 0; bottom = HEIGHT; }
    if (top < pending->top) pending->top = top;
    if (bottom > pending->bottom) pending->bottom = bottom;
    memset(pending->bits + top, 0xff, (bottom - top) * sizeof(*pending->bits));
    return present(pixels, optional);
}

esp_err_t p4_panel_draw_tiles(const uint16_t *pixels, const uint16_t *tiles)
{
    if (!running) return ESP_ERR_INVALID_STATE;
    if (!pixels || !tiles) return ESP_ERR_INVALID_ARG;
    for (int y = 0; y < HEIGHT; ++y) {
        unsigned bits = tiles[y] & FULL_ROW;
        if (!bits) continue;
        pending->bits[y] |= bits;
        if (y < pending->top) pending->top = y;
        if (y >= pending->bottom) pending->bottom = y + 1;
    }
    return present(pixels, true);
}

bool p4_panel_touch_ready(void) { return gt && read_errors < 4; }

bool p4_panel_touch(int *x, int *y)
{
    static int px, py;
    static bool down, multiple;
    static int64_t last_sample;
    if (!gt || !x || !y) return false;
    uint8_t report[6]; // status, track number, little-endian X and Y
    if (gt_read(GT_REPORT, report, sizeof(report)) != ESP_OK) goto io_error;
    if (report[0] & 0x80) {
        const uint8_t ack[] = {GT_REPORT >> 8, GT_REPORT & 255, 0};
        if (i2c_master_transmit(gt, ack, sizeof(ack), 20) != ESP_OK) goto io_error;
        unsigned contacts = report[0] & 15;
        if (contacts > 1) multiple = true;
        if (!contacts) multiple = false;
        unsigned sx = le16(report + 2), sy = le16(report + 4);
        down = !multiple && contacts == 1 && sx < sensor_w && sy < sensor_h;
        if (down) {
            if (sensor_w > sensor_h) {
                px = sy * WIDTH / sensor_h;
                py = sx * HEIGHT / sensor_w;
            } else {
                px = sx * WIDTH / sensor_w;
                py = sy * HEIGHT / sensor_h;
            }
            last_sample = esp_timer_get_time();
        }
    } else if (esp_timer_get_time() - last_sample > 100000) {
        down = false;
    }
    read_errors = 0;
    if (down) { *x = px; *y = py; }
    return down;
io_error:
    if (++read_errors >= 4 || esp_timer_get_time() - last_sample > 100000) down = false;
    if (down) { *x = px; *y = py; }
    return down;
}
