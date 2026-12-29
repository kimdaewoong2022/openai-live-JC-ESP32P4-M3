#include "guition_network.h"
#include "guition_keys.h"

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "driver/uart.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_rom_crc.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

#if CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE || CONFIG_ESP_WIFI_NVS_ENABLED
#error "Keep the default NVS partition untouched. Use wifi_store and api_store."
#endif

static const char *TAG = "guition_net";
static const char *PARTITION = "wifi_store";
static const char *PROFILE_KEY = "profile_v1";
// The serial setup protocol reports failure until both Wi-Fi and SNTP are ready.
static const char *const labels[] = {
    "NET_UNSET", "NET_CONNECTING", "NET_SYNCING", "NET_READY", "NET_FAILED", "NET_FAILED"
};
static _Atomic network_state_t state = NET_UNSET;
static char api_key[512];
static TaskHandle_t worker;

// Only this fixed-size record goes to the dedicated Wi-Fi NVS partition. Keep
// credentials together so a reset during a change cannot mix two profiles.
typedef struct {
    char ssid[33];
    char password[65];
} profile_t;
static nvs_handle_t store;
static bool store_open, save_error;
static profile_t active, saved;

// UI and worker share only this mailbox and a password-free snapshot. Never
// take the mutex across Wi-Fi, serial or flash I/O. Wipe a consumed request.
typedef enum { NO_REQUEST, SCAN, CONNECT, FORGET, STORE_KEY, ERASE_KEY } request_kind_t;
typedef struct {
    request_kind_t kind;
    union {
        profile_t profile;
        char key[512];
    };
} request_t;
static SemaphoreHandle_t guard;
static request_t pending;
static guition_wifi_t info;

network_state_t guition_network_state(void)
{
    return atomic_load(&state);
}

const char *guition_api_key(void)
{
    return api_key;
}

static void report(void)
{
    printf("GUITION/1 %s\n", labels[guition_network_state()]);
    fflush(stdout);
}

static void publish(network_state_t next)
{
    if (atomic_exchange(&state, next) != next) report();
}

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static int hex_digit(uint8_t c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool valid_text(const char *s, size_t max)
{
    if (!s || !*s) return false;
    size_t n = strnlen(s, max + 1);
    if (n > max) return false;
    for (size_t i = 0; i < n; ++i)
        if ((uint8_t)s[i] < 0x20 || s[i] == 0x7f) return false;
    return true;
}

static bool valid_password(const char *s)
{
    if (!valid_text(s, 64) || strlen(s) < 8) return false;
    if (strlen(s) == 64) {
        for (int i = 0; i < 64; ++i)
            if (hex_digit(s[i]) < 0) return false;
    }
    return true;
}

bool guition_wifi_snapshot(guition_wifi_t *out)
{
    if (!guard || !out) return false;
    xSemaphoreTake(guard, portMAX_DELAY);
    bool changed = out->revision != info.revision;
    if (changed) *out = info;
    xSemaphoreGive(guard);
    return changed;
}

static esp_err_t submit(request_kind_t kind, const char *ssid, const char *password)
{
    if (!guard) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(guard, portMAX_DELAY);
    esp_err_t result = ESP_OK;
    if (pending.kind != NO_REQUEST || (kind == SCAN && info.scanning)) {
        result = ESP_ERR_INVALID_STATE;
    } else if (kind == CONNECT && !*password && strcmp(ssid, info.saved_ssid)) {
        result = ESP_ERR_INVALID_ARG;
    } else {
        pending.kind = kind;
        if (kind == SCAN) {
            info.scanning = true;
            info.scan_error = false;
            ++info.revision;
        } else if (kind == CONNECT) {
            strcpy(pending.profile.ssid, ssid);
            strcpy(pending.profile.password, password);
        }
    }
    xSemaphoreGive(guard);
    return result;
}

esp_err_t guition_wifi_scan(void)
{
    return submit(SCAN, NULL, NULL);
}

esp_err_t guition_wifi_connect(const char *ssid, const char *password)
{
    if (!valid_text(ssid, 32) || !password || (*password && !valid_password(password)))
        return ESP_ERR_INVALID_ARG;
    return submit(CONNECT, ssid, password);
}

esp_err_t guition_wifi_forget(void)
{
    return submit(FORGET, NULL, NULL);
}

esp_err_t guition_key_update(const char *key)
{
    if (!guard) return ESP_ERR_INVALID_STATE;
    if (key) {
        size_t n = strnlen(key, sizeof(pending.key));
        if (n < 16 || n >= sizeof(pending.key)) return ESP_ERR_INVALID_ARG;
        for (size_t i = 0; i < n; i++)
            if ((unsigned char)key[i] < '!' || (unsigned char)key[i] > '~')
                return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(guard, portMAX_DELAY);
    bool accept = info.revision && !info.key_busy && !info.key_locked && pending.kind == NO_REQUEST;
    if (accept) {
        pending.kind = key ? STORE_KEY : ERASE_KEY;
        if (key) strcpy(pending.key, key);
        info.key_busy = true;
        info.key_error = false;
        info.has_key = false; // No Live start until the worker publishes the result.
        ++info.revision;
    }
    xSemaphoreGive(guard);
    return accept ? ESP_OK : ESP_ERR_INVALID_STATE;
}

static void publish_key(bool saved_to_flash, bool locked, bool error)
{
    bool flash = guition_keys_flash_mode();
    xSemaphoreTake(guard, portMAX_DELAY);
    info.key_flash = flash;
    if (!info.revision) info.key_unreadable = error;
    if (!error && (saved_to_flash || !api_key[0])) info.key_unreadable = false;
    info.key_locked = locked;
    info.key_saved = saved_to_flash;
    info.key_error = error;
    info.key_busy = false;
    info.has_key = api_key[0] != 0;
    memset(info.key_tail, 0, sizeof(info.key_tail));
    if (info.has_key)
        memcpy(info.key_tail, api_key + strlen(api_key) - 4, 4);
    ++info.revision;
    xSemaphoreGive(guard);
}

static bool is_saved(void)
{
    return saved.ssid[0] && !memcmp(&active, &saved, sizeof(active));
}

static void update_profile(void)
{
    xSemaphoreTake(guard, portMAX_DELAY);
    memcpy(info.ssid, active.ssid, sizeof(info.ssid));
    memcpy(info.saved_ssid, saved.ssid, sizeof(info.saved_ssid));
    info.saved = is_saved();
    info.save_error = save_error;
    ++info.revision;
    xSemaphoreGive(guard);
}

static void restore_profile(void)
{
    // Do not format or erase flash on a read, partition or version error.
    store_open = nvs_flash_init_partition(PARTITION) == ESP_OK &&
                 nvs_open_from_partition(PARTITION, "guition_live", NVS_READWRITE, &store) == ESP_OK;
    size_t size = sizeof(saved);
    esp_err_t err = store_open ? nvs_get_blob(store, PROFILE_KEY, &saved, &size) : ESP_FAIL;
    if (err == ESP_ERR_NVS_NOT_FOUND) return;
    if (err != ESP_OK || size != sizeof(saved) || !valid_text(saved.ssid, 32) ||
        !valid_password(saved.password)) {
        explicit_bzero(&saved, sizeof(saved));
        save_error = true;
    }
}

static void save_profile(void)
{
    if (is_saved()) return;
    save_error = !store_open || nvs_set_blob(store, PROFILE_KEY, &active, sizeof(active)) != ESP_OK ||
                 nvs_commit(store) != ESP_OK;
    if (!save_error) saved = active;
    update_profile();
}

// The event loop only posts the latest link condition. All state transitions,
// timers and ESP-IDF calls below are serialized on the provisioning task.
enum { LINK_DOWN = 1, LINK_UP, LOST_IP };
static enum { OFF, BACKOFF, JOINING, SYNCING, ONLINE } phase;
static int64_t deadline_ms;
static unsigned failures;
static bool verified, station_started;

static void link_event(void *arg, esp_event_base_t base, int32_t id, void *event)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED)
        xTaskNotify(worker, LINK_DOWN, eSetValueWithOverwrite);
    else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP)
        xTaskNotify(worker, LINK_UP, eSetValueWithOverwrite);
    else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP)
        xTaskNotify(worker, LOST_IP, eSetValueWithOverwrite);
}

static esp_err_t start_station(void)
{
    // Avoid the driver's default informational log of the associated SSID.
    esp_log_level_set("wifi", ESP_LOG_NONE);
    esp_log_level_set("wpa", ESP_LOG_NONE);
    esp_netif_config_t sta_config = ESP_NETIF_DEFAULT_WIFI_STA();
    esp_netif_t *sta = esp_netif_new(&sta_config);
    if (!sta) return ESP_ERR_NO_MEM;
    ESP_RETURN_ON_ERROR(esp_netif_attach_wifi_station(sta), TAG, "STA attach");
    ESP_RETURN_ON_ERROR(esp_wifi_set_default_wifi_sta_handlers(), TAG, "STA handlers");
    wifi_init_config_t wifi = WIFI_INIT_CONFIG_DEFAULT();
    wifi.nvs_enable = false;
    ESP_RETURN_ON_ERROR(esp_wifi_init(&wifi), TAG, "Wi-Fi init");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "Wi-Fi RAM");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "STA mode");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, link_event, NULL),
                        TAG, "Wi-Fi events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, link_event, NULL),
                        TAG, "IP events");
    esp_sntp_config_t clock = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    clock.start = false;
    ESP_RETURN_ON_ERROR(esp_netif_sntp_init(&clock), TAG, "SNTP");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "Wi-Fi start");
    if (esp_wifi_set_ps(WIFI_PS_NONE) != ESP_OK) ESP_LOGW(TAG, "Wi-Fi power save unchanged");
    return ESP_OK;
}

static bool ensure_station(void)
{
    // Initialize once, lazily. Without a profile, boot still leaves RF off.
    static bool attempted;
    if (!attempted) {
        attempted = true;
        station_started = start_station() == ESP_OK;
    }
    return station_started;
}

static void begin_connect(const profile_t *profile)
{
    bool switching = phase == JOINING || phase == SYNCING || phase == ONLINE;
    if (switching) esp_wifi_disconnect();
    active = *profile;
    verified = is_saved();
    if (verified) save_error = false;
    failures = 0;
    phase = BACKOFF;
    // Drain the previous association's events before applying new credentials.
    deadline_ms = now_ms() + (switching ? 500 : 0);
    update_profile();
    publish(NET_CONNECTING);
    if (!ensure_station()) {
        phase = OFF;
        publish(NET_FAILED);
    }
}

static void forget_profile(void)
{
    if (store_open) {
        esp_err_t err = nvs_erase_key(store, PROFILE_KEY);
        save_error = (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) || nvs_commit(store) != ESP_OK;
    }
    if (!save_error) explicit_bzero(&saved, sizeof(saved));
    phase = OFF;
    if (station_started) {
        esp_wifi_disconnect();
        wifi_config_t blank = {0};
        esp_wifi_set_config(WIFI_IF_STA, &blank);
    }
    explicit_bzero(&active, sizeof(active));
    update_profile();
    publish(NET_UNSET);
}

static void add_ap(guition_ap_t *aps, unsigned *count, const wifi_ap_record_t *ap)
{
    const char *ssid = (const char *)ap->ssid;
    if (!valid_text(ssid, 32)) return;
    switch (ap->authmode) {
        case WIFI_AUTH_WPA2_PSK:
        case WIFI_AUTH_WPA_WPA2_PSK:
        case WIFI_AUTH_WPA3_PSK:
        case WIFI_AUTH_WPA2_WPA3_PSK:
            break;
        default:
            return;
    }
    // A mesh may advertise the same network on many APs. Keep one entry,
    // with its strongest signal, without allocating a whole scan-sized array.
    unsigned index = 0;
    while (index < *count && strcmp(aps[index].ssid, ssid)) ++index;
    if (index == GUITION_MAX_AP) --index;
    if (index < *count && aps[index].rssi >= ap->rssi) return;
    if (index == *count) ++*count;
    while (index > 0 && aps[index - 1].rssi < ap->rssi) {
        aps[index] = aps[index - 1];
        --index;
    }
    strcpy(aps[index].ssid, ssid);
    aps[index].rssi = ap->rssi;
}

static void scan_networks(void)
{
    // IDF cannot scan during an association attempt. Pause only that attempt,
    // never a working connection. The blocking call runs off the touch task.
    bool interrupted = phase == JOINING;
    if (interrupted) {
        esp_wifi_disconnect();
        phase = BACKOFF;
    }
    guition_ap_t aps[GUITION_MAX_AP] = {0};
    unsigned count = 0;
    uint16_t found = 0;
    bool ok = ensure_station() && esp_wifi_scan_start(NULL, true) == ESP_OK &&
              esp_wifi_scan_get_ap_num(&found) == ESP_OK;
    for (unsigned i = 0; ok && i < found; ++i) {
        wifi_ap_record_t ap;
        ok = esp_wifi_scan_get_ap_record(&ap) == ESP_OK;
        if (ok) add_ap(aps, &count, &ap);
    }
    if (!ok && station_started) esp_wifi_clear_ap_list();
    // Leave the worker in BACKOFF to drain a delayed disconnect notification
    // even when the scan itself returned immediately with a driver error.
    if (interrupted) deadline_ms = now_ms() + 500;
    xSemaphoreTake(guard, portMAX_DELAY);
    info.scanning = false;
    info.scan_error = !ok;
    info.count = ok ? count : 0;
    memcpy(info.aps, aps, sizeof(aps));
    ++info.revision;
    xSemaphoreGive(guard);
}

static void service_request(void)
{
    request_t request;
    xSemaphoreTake(guard, portMAX_DELAY);
    request = pending;
    explicit_bzero(&pending, sizeof(pending));
    xSemaphoreGive(guard);
    if (request.kind == SCAN) {
        scan_networks();
    } else if (request.kind == CONNECT) {
        if (request.profile.password[0])
            begin_connect(&request.profile);
        else if (!strcmp(request.profile.ssid, saved.ssid))
            begin_connect(&saved);
    } else if (request.kind == FORGET) {
        forget_profile();
    } else if (request.kind == STORE_KEY || request.kind == ERASE_KEY) {
        // The radio supplies entropy for a fresh GCM nonce even when saving
        // a manually entered key before the first Wi-Fi connection.
        bool saving = request.kind == STORE_KEY;
        esp_err_t err = !saving ? guition_keys_delete() :
                        ensure_station() ? guition_keys_save(request.key) : ESP_FAIL;
        if (err == ESP_OK) {
            explicit_bzero(api_key, sizeof(api_key));
            if (saving) strcpy(api_key, request.key);
        }
        publish_key(err == ESP_OK ? saving : info.key_saved, false, err != ESP_OK);
    }
    explicit_bzero(&request, sizeof(request));
}

static esp_err_t join(void)
{
    wifi_config_t config = {0};
    config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    config.sta.pmf_cfg.capable = true;
    memcpy(config.sta.ssid, active.ssid, sizeof(config.sta.ssid));
    memcpy(config.sta.password, active.password, sizeof(config.sta.password));
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &config);
    explicit_bzero(&config, sizeof(config));
    return err == ESP_OK ? esp_wifi_connect() : err;
}

static void retry(int64_t now)
{
    if (failures < 6) ++failures;
    // Do not hammer an AP with an unverified password. Saved networks keep
    // retrying with backoff, including when an AP is absent during boot.
    if (!verified && failures >= 2) {
        phase = OFF;
        explicit_bzero(active.password, sizeof(active.password));
        publish(NET_FAILED);
        return;
    }
    phase = BACKOFF;
    deadline_ms = now + (1000 << (failures - 1));
    publish(failures < 4 ? NET_CONNECTING : NET_FAILED);
}

static bool associated_with_active(void)
{
    // A delayed DHCP event from the last network must not commit the next
    // password while the station is still searching or authenticating.
    wifi_ap_record_t ap = {0};
    return esp_wifi_sta_get_ap_info(&ap) == ESP_OK &&
           !strncmp((const char *)ap.ssid, active.ssid, sizeof(active.ssid));
}

static void network_tick(void)
{
    service_request();
    const int64_t now = now_ms();
    uint32_t event;
    if (xTaskNotifyWait(0, UINT32_MAX, &event, 0) == pdTRUE) {
        if (event == LINK_UP && phase == JOINING && associated_with_active()) {
            verified = true;
            save_profile();
            phase = SYNCING;
            failures = 0;
            deadline_ms = now + 45000;
            publish(NET_SYNCING);
            // Consume any previous notification before starting a fresh sync.
            esp_netif_sntp_sync_wait(0);
            if (esp_netif_sntp_start() != ESP_OK) publish(NET_CLOCK_FAILED);
        } else if (event == LOST_IP && (phase == ONLINE || phase == SYNCING)) {
            // The association may still be active after the DHCP lease expires.
            esp_wifi_disconnect();
            retry(now);
        } else if (event == LINK_DOWN && phase != BACKOFF && phase != OFF) {
            retry(now);
        }
    }
    if (phase == BACKOFF && now >= deadline_ms) {
        phase = JOINING;
        deadline_ms = now + 25000;
        if (join() != ESP_OK) retry(now);
    } else if (phase == JOINING && now >= deadline_ms) {
        // Association without DHCP must not leave the UI connecting forever.
        esp_wifi_disconnect();
        retry(now);
    } else if (phase == SYNCING) {
        if (esp_netif_sntp_sync_wait(0) == ESP_OK) {
            phase = ONLINE;
            publish(NET_READY);
        } else if (now >= deadline_ms) {
            publish(NET_CLOCK_FAILED);
            deadline_ms = now + 60000;
            esp_netif_sntp_start();
        }
    }
}

// Wired USB only. Hex framing prevents embedded newlines; the CRC detects
// dropped UART bytes. Neither provides confidentiality on an untrusted cable.
static bool provision(uint8_t *data, size_t size, bool key_only)
{
    if ((size & 1) || size < 2 * (16 + 4)) return false;
    for (size_t i = 0; i < size; i += 2) {
        int a = hex_digit(data[i]), b = hex_digit(data[i + 1]);
        if (a < 0 || b < 0) return false;
        data[i / 2] = (a << 4) | b;
    }
    size_t n = size / 2 - 4;
    uint32_t crc = esp_rom_crc32_le(0, data, n);
    for (unsigned i = 0; i < 4; ++i)
        if (data[n + i] != (uint8_t)(crc >> (8 * i))) return false;
    size_t key = key_only ? 0 : 2 + data[0] + data[1];
    if (n < key + 16 || n - key >= sizeof(api_key)) return false;
    for (size_t i = key; i < n; ++i)
        if (data[i] < 0x21 || data[i] > 0x7e) return false;

    if (key_only) {
        memcpy(api_key, data, n);
        publish_key(false, !guition_keys_available(), false);
        return true;
    }
    size_t ssid = data[0], pass = data[1];
    if (ssid > 32 || pass > 64 || memchr(data + 2, 0, ssid + pass)) return false;
    profile_t profile = {0};
    memcpy(profile.ssid, data + 2, ssid);
    memcpy(profile.password, data + 2 + ssid, pass);
    bool valid = valid_text(profile.ssid, 32) && valid_password(profile.password);
    if (valid) {
        memcpy(api_key, data + key, n - key);
        publish_key(false, !guition_keys_available(), false);
        begin_connect(&profile);
    }
    explicit_bzero(&profile, sizeof(profile));
    return valid;
}

static bool valid_nonce(const uint8_t *nonce)
{
    for (int i = 0; i < 16; ++i)
        if (hex_digit(nonce[i]) < 0) return false;
    return true;
}

static void command(uint8_t *line, size_t len)
{
    if (len == 8 && !memcmp(line, "GUITION?", 8)) {
        report();
    } else if (len == 25 && !memcmp(line, "GUITION? ", 9) && valid_nonce(line + 9)) {
        printf("GUITION/1 %.16s %s\n", (const char *)line + 9, labels[guition_network_state()]);
        fflush(stdout);
    } else if (len == 26 && !memcmp(line, "GUITION2? ", 10) && valid_nonce(line + 10)) {
        printf("GUITION/2 %.16s %s %s\n", (const char *)line + 10, labels[guition_network_state()],
               api_key[0] ? "KEY_SET" : "KEY_UNSET");
        fflush(stdout);
    } else if (len == 29 && !memcmp(line, "GUITIONSCAN? ", 13) && valid_nonce(line + 13)) {
        // Bench test on an unconfigured board. Run the UI's scan and report
        // only its count. Never interrupt a user's connection or expose names.
        int count = -1;
        if (!api_key[0] && guition_network_state() == NET_UNSET && guition_wifi_scan() == ESP_OK) {
            service_request();
            xSemaphoreTake(guard, portMAX_DELAY);
            if (!info.scan_error && !info.scanning) count = (int)info.count;
            xSemaphoreGive(guard);
        }
        printf("GUITION/2 %.16s SCAN %d\n", (const char *)line + 13, count);
        fflush(stdout);
    } else if (len >= 5 && (!memcmp(line, "SET1 ", 5) || !memcmp(line, "KEY1 ", 5))) {
        bool key_only = line[0] == 'K';
        bool ready = key_only || guition_network_state() == NET_UNSET;
        xSemaphoreTake(guard, portMAX_DELAY);
        ready = ready && !api_key[0] && !info.key_busy;
        if (ready) info.key_busy = true;
        xSemaphoreGive(guard);
        if (!ready) {
            puts("GUITION/1 LOCKED");
        } else if (!provision(line + 5, len - 5, key_only)) {
            xSemaphoreTake(guard, portMAX_DELAY);
            info.key_busy = false;
            xSemaphoreGive(guard);
            puts("GUITION/1 INVALID");
        }
        fflush(stdout);
    }
}

static void network_start(void)
{
    bool locked = !guition_keys_available();
    esp_err_t err = locked ? ESP_ERR_INVALID_STATE : guition_keys_load(api_key);
    publish_key(err == ESP_OK, locked, !locked && err != ESP_OK && err != ESP_ERR_NOT_FOUND);
    printf("GUITION/1 KEY_STORE %s %s\n",
           locked ? "UNAVAILABLE" : guition_keys_flash_mode() ? "FLASH" : "HMAC",
           err == ESP_OK ? "LOADED" : err == ESP_ERR_NOT_FOUND ? "EMPTY" : "ERROR");
    restore_profile();
    if (saved.ssid[0]) {
        begin_connect(&saved);
    } else {
        update_profile();
        report();
    }
}

static void network_task(void *arg)
{
    // 5 bytes prefix + 2 * (2 lengths + 32 SSID + 64 password + 511 key + CRC32).
    static uint8_t line[1280];
    uint8_t chunk[128];
    size_t length = 0;
    bool discard = false;
    int64_t stale_ms = 0;
    network_start();
    for (;;) {
        int count = uart_read_bytes(UART_NUM_0, chunk, sizeof(chunk), pdMS_TO_TICKS(50));
        if (length && now_ms() > stale_ms) {
            explicit_bzero(line, length);
            length = 0;
            discard = true;
        }
        if (count > 0) stale_ms = now_ms() + 3000;
        for (int i = 0; i < count; ++i) {
            uint8_t c = chunk[i];
            if (c == '\n') {
                size_t n = length;
                if (n && line[n - 1] == '\r') --n;
                if (discard) puts("GUITION/1 INVALID");
                else if (n) command(line, n);
                explicit_bzero(line, length);
                length = 0;
                discard = false;
            } else if (length == sizeof(line) || c == 0) {
                discard = true;
            } else if (!discard) {
                line[length++] = c;
            }
        }
        if (count > 0) explicit_bzero(chunk, count);
        network_tick();
    }
}

esp_err_t guition_network_init(void)
{
    if (worker) return ESP_OK;
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "TCP/IP");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "event loop");
    // UART0 is already configured at 115200 by the ESP-IDF console. Read its
    // RX ring directly, bypassing any line editor, history, or input echo.
    ESP_RETURN_ON_ERROR(uart_driver_install(UART_NUM_0, 2048, 0, 0, NULL, 0), TAG, "UART0");
    guard = xSemaphoreCreateMutex();
    if (!guard || xTaskCreate(network_task, "guition_net", 12288, NULL, 4, &worker) != pdPASS) {
        if (guard) vSemaphoreDelete(guard);
        guard = NULL;
        uart_driver_delete(UART_NUM_0);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
