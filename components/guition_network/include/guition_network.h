#pragma once

#include "esp_err.h"
#include "guition_wifi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NET_UNSET, NET_CONNECTING, NET_SYNCING, NET_READY, NET_FAILED, NET_CLOCK_FAILED
} network_state_t;

// Owns the TCP/IP stack, default event loop, station and UART0 receiver.
esp_err_t guition_network_init(void);
network_state_t guition_network_state(void);

// Start with a zeroed snapshot. Only copies and returns true on a new revision.
bool guition_wifi_snapshot(guition_wifi_t *out);

// Nonblocking requests. ESP_OK means queued. A successful DHCP lease commits
// the new network. Use an empty password to retry the saved SSID as-is.
esp_err_t guition_wifi_scan(void);
esp_err_t guition_wifi_connect(const char *ssid, const char *password);
esp_err_t guition_wifi_forget(void);

// The SDK borrows a stable pointer. Only update while no session can read it.
// Pass NULL to remove the key. Check key_busy/key_error in the next snapshot.
esp_err_t guition_key_update(const char *key);
const char *guition_api_key(void);

#ifdef __cplusplus
}
#endif
