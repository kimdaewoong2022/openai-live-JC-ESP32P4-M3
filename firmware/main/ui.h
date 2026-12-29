#pragma once
#include "guition_wifi.h"
#include "language.h"
#include "live_transcript.h"
#include <stdint.h>
#include <stdbool.h>

enum { SIDE = 480, HEIGHT = 800 };
#define UI_MOTION_PIXELS (480 * 192)
typedef enum {
    HOME, SETTINGS, CHAT, PREVIEW,
    WIFI_LIST, WIFI_PASSWORD, WIFI_FORGET,
    API_KEYS, API_INPUT, API_QR, API_CERT, API_CONFIRM, API_DELETE, API_STORAGE,
    LANGUAGE
} page_t;
typedef enum { CHECKING, PASSED, FAILED } check_t;
typedef enum { UNSET, JOINING, SYNCING, READY, OFFLINE, CLOCK_ERROR } ui_net_t;
typedef enum { CLOSED, STARTING, LISTENING, MUTED_MIC, ENDING, FINISHED, INTERRUPTED } call_t;
typedef enum { IDLE, RECORDING, TEST_DONE, TEST_ERROR } test_t;
typedef enum { TONE_IDLE, TONE_PLAYING, TONE_SENT, TONE_ERROR } tone_t;
typedef enum {
    EXPORT_OFFLINE, EXPORT_WAITING, EXPORT_EMPTY, EXPORT_READY,
    EXPORT_SENDING, EXPORT_SENT, EXPORT_ERROR
} export_state_t;

typedef struct {
    uint16_t *pixels;
    const uint16_t *orbs;
    const uint8_t *font;
    page_t page;
    check_t sdk;
    bool touch_ok, pressed, stroke, dragging_volume;
    unsigned theme, duration;
    unsigned language;
    page_t language_return;
    bool language_error;
    int start_x, start_y;
    int top, bottom; // dirty rows, inclusive top and exclusive bottom

    ui_net_t net;
    guition_wifi_t wifi;
    char ssid[33], password[65];
    unsigned wifi_page;
    bool wifi_request_error, uppercase, symbols, reveal;
    uint32_t password_activity, wifi_press_revision;
    int pressed_key;

    bool key_saved, key_error, key_locked, from_phone, saving_usb;
    char key_tail[5]; // Last four characters only, never the stored secret
    char key_input[512]; // Transient direct entry or physical confirmation
    int key_pos;
    const uint8_t *qr; // Row-major black = 1, one byte per module, no quiet zone
    int qr_size;
    unsigned qr_seconds;
    char cert_hex[65]; // SHA-256 certificate fingerprint as 64 hex digits
    call_t call;
    bool start_armed, standby, retryable;
    export_state_t export_state, export_armed;
    bool export_partial, export_panel, export_hex, export_full;
    unsigned export_progress;
    unsigned volume;
    tone_t tone;
    uint16_t *motion_bg;   // Unmodified orb rows, allocated once in external RAM
    // 15 bits per scan line. One bit covers one aligned RGB565 cache line.
    uint16_t motion_tiles[HEIGHT], motion_dirty[HEIGHT];
    uint32_t motion_ms;
    unsigned mic_level, speaker_level;
    bool motion_off;
    int motion_center;
    const char *notice;
    live_transcript_t captions;
    int offset, max_offset;
    uint32_t preview_at;
    unsigned preview_step;
} ui_t;

typedef enum {
    NONE, CALL, HANG_UP, MUTE_MIC, UNMUTE_MIC,
    SCAN_WIFI, JOIN_WIFI, FORGET_WIFI, START_QR, STOP_QR, SAVE_KEY, SAVE_USB_KEY, DELETE_KEY,
    PLAY_TONE, VOLUME_CHANGE, EXPORT_NOTES, CANCEL_NOTES, SET_LANGUAGE
} action_t;
// JOIN_WIFI exposes the input only until the network task has copied the request.
void ui_wifi_submitted(ui_t *ui, bool accepted);
void ui_wifi_cancel(ui_t *ui);
// Stop the HTTPS server when a phone key arrives. Confirm locally before saving.
void ui_key_received(ui_t *ui, const char *key, uint32_t now_ms);
// After SAVE_KEY, DELETE_KEY, cancellation or error, wipe all pending input.
void ui_key_done(ui_t *ui, bool ok);
void ui_render(ui_t *ui);
void ui_tick(ui_t *ui, uint32_t now_ms);
void ui_captions(ui_t *ui);
// Redraw the USB control or progress in the confirmation panel.
void ui_export_bar(ui_t *ui);
void ui_preview(ui_t *ui, uint32_t now_ms);
action_t ui_input(ui_t *ui, int x, int y, bool down, uint32_t now_ms);

// Animation touches only the cached orb or the small speaking indicator.
void ui_motion_prime(ui_t *ui, int center);
void ui_motion_indicator(ui_t *ui);
bool ui_animate(ui_t *ui, uint32_t now_ms, unsigned mic, unsigned speaker);
void ui_chat_time(ui_t *ui);
