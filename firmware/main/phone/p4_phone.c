#include "p4_phone.h"

#include <string.h>
#include "../wifi.h"
#include "guition_phone.h"
#include "pairing_qr.h"

static guition_phone_t snapshot;
static uint8_t modules[PAIRING_QR_SIDE * PAIRING_QR_SIDE];
static uint32_t network_epoch;
static bool running;

static int encode_qr(unsigned language)
{
    // A display hint in the fragment stays on the phone. Leave the server's
    // snapshot and the original Korean QR format unchanged.
    static const char suffixes[LANG_COUNT][4] = {
        [LANG_KO] = "", [LANG_EN] = ".en", [LANG_JA] = ".ja",
        [LANG_ZH] = ".zh", [LANG_ES] = ".es",
    };
    const char *suffix = suffixes[language < LANG_COUNT ? language : LANG_KO];
    char url[sizeof snapshot.url];
    size_t n = strnlen(snapshot.url, sizeof snapshot.url), extra = strlen(suffix) + 1;
    if (n + extra > sizeof url) return 0;
    memcpy(url, snapshot.url, n);
    memcpy(url + n, suffix, extra);
    int size = pairing_qr_encode(url, modules);
    explicit_bzero(url, sizeof url);
    return size;
}

void p4_phone_cancel(ui_t *ui)
{
    if (running) guition_phone_cancel();
    running = false;
    explicit_bzero(&snapshot, sizeof(snapshot));
    explicit_bzero(modules, sizeof(modules));
    ui->qr = NULL;
    ui->qr_size = 0;
    ui->qr_seconds = 0;
    explicit_bzero(ui->cert_hex, sizeof(ui->cert_hex));
}

esp_err_t p4_phone_start(ui_t *ui)
{
    p4_phone_cancel(ui);
    if (ui->page != API_QR) return ESP_ERR_INVALID_STATE;
    network_epoch = p4_wifi_epoch();
    esp_err_t err = p4_wifi_connected() && !ui->key_locked
                        ? guition_phone_start() : ESP_ERR_INVALID_STATE;
    running = err == ESP_OK;
    if (!running) ui_key_done(ui, false);
    return err;
}

void p4_phone_poll(ui_t *ui, uint32_t now_ms)
{
    if (!running) return;
    if (ui->page != API_QR && ui->page != API_CERT) {
        p4_phone_cancel(ui);
        return;
    }
    // A disconnect followed by a quick reconnect can reuse the same IP.
    // Revoke the previous QR even if the UI never observed the offline state.
    if (p4_wifi_connected() && network_epoch == p4_wifi_epoch() && !ui->key_locked) {
        if (!guition_phone_snapshot(&snapshot) || snapshot.state == PHONE_STARTING)
            return;
        if (snapshot.state == PHONE_READY) {
            if (!ui->qr_size) {
                ui->qr_size = encode_qr(ui->language);
                if (ui->qr_size) {
                    ui->qr = modules;
                    memcpy(ui->cert_hex, snapshot.fingerprint, sizeof(ui->cert_hex));
                }
            }
            if (ui->qr_size) {
                ui->qr_seconds = snapshot.seconds;
                ui_render(ui);
                return;
            }
        } else if (snapshot.state == PHONE_PENDING && guition_phone_take(ui->key_input)) {
            p4_phone_cancel(ui);
            // Keep the key only in the confirmation UI until the user acts.
            ui_key_received(ui, ui->key_input, now_ms);
            return;
        }
    }
    p4_phone_cancel(ui);
    ui_key_done(ui, false);
}
