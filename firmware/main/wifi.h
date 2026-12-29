#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Call init, scan, connect and disconnect from one control task.
// Connect returns when the association request is accepted. Poll ready for IP and SNTP.
esp_err_t p4_wifi_init(void);
esp_err_t p4_wifi_scan(unsigned *count); // Blocking USB diagnostic
esp_err_t p4_wifi_connect(const char *ssid, const char *password);
bool p4_wifi_connected(void); // IPv4 assigned, including while waiting for SNTP
bool p4_wifi_ip(char address[16]);
bool p4_wifi_ready(void);
uint32_t p4_wifi_epoch(void);
// Cached since boot, no radio RPC. ps_ok means WIFI_PS_NONE was accepted.
// losses counts unrequested link/IP losses. Reason 0 means unknown or IP-only.
void p4_wifi_health(unsigned *ps_ok, unsigned *losses, unsigned *last_reason);
void p4_wifi_disconnect(void);

#define P4_SCAN_MAX 32
typedef struct {
    char ssid[33];
    int8_t rssi;
    bool supported;
} p4_ap_t;

// Start or join a scan. Read consumes the result once, strongest signals first.
// ESP_ERR_NOT_FINISHED means the worker is still scanning. No blocking I/O.
esp_err_t p4_scan_start(void);
esp_err_t p4_scan_read(p4_ap_t out[P4_SCAN_MAX], unsigned *count);

#ifdef __cplusplus
}
#endif
