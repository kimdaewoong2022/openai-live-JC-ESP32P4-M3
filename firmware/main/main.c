// OpenAI Live for the portrait JC-ESP32P4-M3-DEV. Never open a session on boot.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_heap_caps.h"
#include "esp_psram.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "p4_audio.h"
#include "p4_bus.h"
#include "screen.h"
#include "p4_live.h"
#include "p4_notes.h"
#include "p4_keyboard.h"
#include "settings.h"
#include "language.h"
#include "wifi.h"

#if !CONFIG_IDF_TARGET_ESP32P4 || !CONFIG_ESP32P4_SELECTS_REV_LESS_V3 || !CONFIG_SPIRAM || !CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
#error "Expected JC-ESP32P4-M3-DEV v1.x with PSRAM and native USB"
#endif

static bool sdk_ok, radio_ok, saved, button_ok;
static live_settings_t profile;
static unsigned volume = 35;
static char line[1344];

static void status(void)
{
    printf("P4 STATUS version=1 sdk=%d radio=%d ready=%d key=%d saved=%d busy=%d volume=%u button=%d psram=%u heap=%u lcd=%u touch=%u page=%u taps=%u lang=%u\n",
           sdk_ok, radio_ok, p4_wifi_ready(), p4_live_has_key(), saved, p4_live_active(),
           volume, button_ok, (unsigned)esp_psram_get_size(),
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
           screen_ready(),screen_touch(),screen_page(),screen_taps(),screen_language());
}

static int digit(char c)
{
    if (c >= '0' && c <= '9') return c-'0';
    if (c >= 'a' && c <= 'f') return c-'a'+10;
    return -1;
}

static bool field(char **cursor, char *dest, size_t size, char end)
{
    char *s = *cursor;
    size_t used = 0;
    while (*s && *s != end) {
        int a = digit(s[0]), b = digit(s[1]);
        if (a < 0 || b < 0 || (a == 0 && b == 0) || used >= size-1) return false;
        dest[used++] = (char)((a << 4) | b);
        s += 2;
    }
    if (!used || *s != end) return false;
    dest[used] = 0;
    *cursor = s + (end != 0);
    return true;
}

static esp_err_t configure(char *args)
{
    if (!radio_ok || !sdk_ok) return ESP_ERR_INVALID_STATE;
    live_settings_t tmp = {.language=profile.language};
    esp_err_t rc = ESP_ERR_INVALID_ARG;
    if (field(&args, tmp.ssid, sizeof(tmp.ssid), ' ') &&
        field(&args, tmp.password, sizeof(tmp.password), ' ') &&
        field(&args, tmp.key, sizeof(tmp.key), 0) &&
        strlen(tmp.password)>=8 && strlen(tmp.key)>=16) {
        rc = p4_live_set_key(tmp.key);
        if (rc == ESP_OK) {
            rc = p4_wifi_connect(tmp.ssid, tmp.password);
            if (rc == ESP_OK) {
                profile = tmp;
                screen_sync(false);
            } else {
                p4_live_set_key(profile.key);
            }
        }
    }
    explicit_bzero(&tmp, sizeof(tmp));
    return rc;
}

static void reply(const char *what, esp_err_t err)
{
    printf("P4 RESULT cmd=%s ok=%d err=%d\n", what, err == ESP_OK, (int)err);
}

static void command(char *s)
{
    if (!strcmp(s, "STATUS")) {
        status();
    } else if (!strcmp(s, "PERF")) {
        screen_perf_stats();
    } else if (!strcmp(s, "HEALTH")) {
        p4_live_health();
    } else if (!strcmp(s, "MOTION")) {
        screen_motion_stats();
    } else if (!strcmp(s,"MOTION 0") || !strcmp(s,"MOTION 1")) {
        bool changed=!p4_live_active() && screen_motion_set(s[7]=='1');
        reply("MOTION",changed ? ESP_OK : ESP_ERR_INVALID_STATE);
    } else if (!strcmp(s, "STOP")) {
        p4_live_stop();
        reply("STOP", ESP_OK);
    } else if (!strncmp(s, "VOLUME ", 7)) {
        char *end;
        long v = strtol(s+7, &end, 10);
        if (*end || end == s+7 || v < 0 || v > 100) reply("VOLUME", ESP_ERR_INVALID_ARG);
        else {
            volume = (unsigned)v;
            p4_volume(volume);
            screen_sync(false);
            reply("VOLUME", ESP_OK);
        }
    } else if (p4_live_active() || screen_busy() || notes_transferring()) {
        reply("BUSY", ESP_ERR_INVALID_STATE);
    } else if (!strcmp(s,"PLAYTEST BASE") || !strcmp(s,"PLAYTEST 80") ||
               !strcmp(s,"PLAYTEST 200") || !strcmp(s,"PLAYTEST 480") ||
               !strcmp(s,"PLAYTEST GAP") || !strcmp(s,"PLAYTEST REPAIR")) {
        unsigned hold=!strcmp(s,"PLAYTEST 80") ? 80 : !strcmp(s,"PLAYTEST 480") ? 480 : 200;
        unsigned loss=!strcmp(s,"PLAYTEST GAP") ? 1 : !strcmp(s,"PLAYTEST REPAIR") ? 2 : 0;
        reply("PLAYTEST",screen_page()!=0 ? ESP_ERR_INVALID_STATE :
              p4_live_playtest(hold,!strcmp(s,"PLAYTEST BASE"),loss));
    } else if (!strcmp(s, "AUDIO")) {
        reply("AUDIO", p4_audio_test());
    } else if (!strcmp(s, "PEER")) {
        reply("PEER", p4_live_check());
    } else if (!strcmp(s, "SCAN")) {
        unsigned count = 0;
        esp_err_t rc = p4_wifi_scan(&count);
        printf("P4 SCAN count=%u\n", count);
        reply("SCAN", rc);
    } else if (!strncmp(s, "SET ", 4)) {
        reply("SET", configure(s+4));
    } else if (!strcmp(s, "SAVE")) {
        esp_err_t rc = p4_wifi_ready() && p4_live_has_key() ?
                       settings_save(&profile) : ESP_ERR_INVALID_STATE;
        if (rc == ESP_OK) { saved=true; screen_sync(true); }
        reply("SAVE", rc);
    } else if (!strcmp(s, "FORGET")) {
        p4_wifi_disconnect();
        p4_live_set_key(NULL);
        (void)p4_live_set_language(LANG_KO);
        explicit_bzero(&profile, sizeof(profile));
        esp_err_t rc = settings_erase();
        if (!rc) { saved=false; screen_sync(true); }
        reply("FORGET", rc);
    } else if (!strcmp(s, "START")) {
        reply("START", p4_live_start());
    } else {
        reply("INVALID", ESP_ERR_INVALID_ARG);
    }
    fflush(stdout);
}

// SW1 is also the boot strap pin. Act on debounced release only after a
// stable high has been seen since boot. A long idle press is a local test.
static void button(void)
{
    static int64_t changed, pressed;
    static int previous = 1, stable = -1;
    static bool armed;
    int64_t now = esp_timer_get_time();
    int level = gpio_get_level(GPIO_NUM_35);
    if (level != previous) {
        previous = level;
        changed = now;
    }
    if (now - changed < 50000 || level == stable) return;
    stable = level;
    if (level == 0) {
        if (armed) pressed = now;
        return;
    }
    armed = true;
    if (!pressed) return;
    int64_t duration = now-pressed;
    pressed = 0;
    if (duration > 10000000) return;
    if (p4_live_active()) command("STOP");
    else if (duration >= 1500000) command("AUDIO");
    else command("START");
}

static void controller(void *unused)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    usb_serial_jtag_driver_config_t uart = { .rx_buffer_size = 4096, .tx_buffer_size = 4096 };
    bool serial_ok = usb_serial_jtag_driver_install(&uart) == ESP_OK;
    if (serial_ok) usb_serial_jtag_vfs_use_driver();
    const gpio_config_t sw = {
        .pin_bit_mask = 1ULL << GPIO_NUM_35, .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE, .intr_type = GPIO_INTR_DISABLE
    };
    button_ok = gpio_config(&sw) == ESP_OK;
    printf("P4 BOOT version=1 usb=%d psram=%u\n", serial_ok, (unsigned)esp_psram_get_size());
    esp_err_t i2c = p4_bus_init();
    if (i2c) printf("P4 BUS err=%d\n", (int)i2c);
    esp_err_t radio = p4_wifi_init();
    radio_ok = radio == ESP_OK;
    esp_err_t sdk = p4_live_init();
    sdk_ok = sdk == ESP_OK;
    esp_err_t load = settings_load(&profile);
    saved = load == ESP_OK;
    if (sdk_ok) (void)p4_live_set_language(profile.language);
    if (saved && sdk_ok && profile.key[0]) (void)p4_live_set_key(profile.key);
    if (saved && radio_ok && profile.ssid[0]) (void)p4_wifi_connect(profile.ssid, profile.password);
    screen_init(&profile,&saved,&volume,sdk_ok);
    size_t capacity=NOTES_CAPACITY;
    uint8_t *storage=NULL;
    while (capacity>=64*1024 && !storage) {
        storage=heap_caps_malloc(capacity,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if (!storage) capacity/=2;
    }
    printf("P4 KEYBOARD init=%u\n",(unsigned)keyboard_init());
    notes_init(storage,capacity);
    printf("P4 READY sdk=%d radio=%d config=%d\n", (int)sdk, (int)radio, (int)load);
    status();

    unsigned used = 0;
    int64_t last = 0;
    bool discard = false;
    for (;;) {
        p4_live_poll();
        notes_poll();
        screen_poll();
        if (button_ok) button();
        if (!serial_ok) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        uint8_t buf[128];
        int n = usb_serial_jtag_read_bytes(buf, sizeof(buf), pdMS_TO_TICKS(10));
        if (used && esp_timer_get_time() - last > 5000000) {
            explicit_bzero(line, sizeof(line));
            used = 0;
            discard = true;
        }
        if (n > 0) last = esp_timer_get_time();
        for (int i = 0; i < n; ++i) {
            unsigned c = buf[i];
            if (c == '\n' || c == '\r') {
                if (used && !discard) command(line);
                explicit_bzero(line, sizeof(line));
                used = 0;
                discard = false;
            } else if (c < 32 || c > 126 || used >= sizeof(line)-1) discard = true;
            else if (!discard) line[used++] = (char)c;
        }
        explicit_bzero(buf, sizeof(buf));
    }
}

// Release the ROM startup RAM before allocating the larger UI/control stack.
// The early FreeRTOS bootstrap task only needs to create this task.
void app_main(void)
{
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(controller, "p4_ui", 16384, NULL, 2,
                                           NULL, 0)==pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}
