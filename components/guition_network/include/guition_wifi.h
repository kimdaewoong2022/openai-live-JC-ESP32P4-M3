#pragma once

#include <stdbool.h>
#include <stdint.h>

enum { GUITION_MAX_AP = 32 };

typedef struct {
    char ssid[33];
    int8_t rssi;
} guition_ap_t;

// Safe to render on the UI task. The list contains visible WPA2/WPA3 Personal
// networks, strongest first. Never copy the password or API key here.
typedef struct {
    guition_ap_t aps[GUITION_MAX_AP];
    unsigned count;
    bool scanning, scan_error;
    bool saved, save_error, has_key;
    bool key_saved, key_locked, key_error, key_busy, key_flash, key_unreadable;
    char key_tail[5];     // For physical confirmation, no full key in the snapshot.
    char ssid[33];       // Current connection or attempted SSID
    char saved_ssid[33]; // Last successful, persistent connection
    uint32_t revision;
} guition_wifi_t;
