// Exercise the board's control API with the real Live offer builder. The
// mock adapter retains a shallow copy at init, just like live_esp32.cpp.
#include "p4_live.h"
#include "p4_audio.h"
#include "p4_notes.h"
#include "wifi.h"
#include "language.h"
#include "live.h"
#include "live_esp32.h"
#include "cJSON.h"
#include <assert.h>
#include <string.h>

static live_esp32_config_t adapter;
static bool busy;
static const char sentinel[] = "offline-test-placeholder";

esp_err_t live_esp32_init(const live_esp32_config_t *config)
{
    assert(!adapter.instructions && !config->instant_connect);
    adapter = *config;
    return ESP_OK;
}
void live_esp32_status(live_esp32_status_t *s) { *s = (live_esp32_status_t){.busy = busy}; }
esp_err_t live_esp32_start(void) { busy = true; return ESP_OK; }
void live_esp32_stop(void) { busy = false; }
void live_esp32_network_changed(bool online) {}
void live_esp32_mute(bool mute) {}
esp_err_t live_esp32_peer_test(void) { return ESP_FAIL; }
esp_err_t live_esp32_test_hold(unsigned h, unsigned r, unsigned l) { return ESP_FAIL; }
bool p4_wifi_ready(void) { return true; }
uint32_t p4_wifi_epoch(void) { return 1; }
void p4_wifi_health(unsigned *ps, unsigned *losses, unsigned *reason) {}
esp_err_t p4_audio_open(void *ctx) { return ESP_FAIL; }
void p4_audio_close(void *ctx) {}
esp_err_t p4_audio_read(void *ctx, int16_t *pcm, size_t n) { return ESP_FAIL; }
esp_err_t p4_audio_write(void *ctx, const int16_t *pcm, size_t n) { return ESP_FAIL; }
esp_err_t p4_audio_silence(void *ctx, size_t n) { return ESP_FAIL; }
uint32_t p4_audio_starvations(void *ctx) { return 0; }
void notes_begin(uint32_t now) {}
void notes_stop(uint32_t now) {}
void notes_finish(uint32_t now) {}
void notes_discard(void) {}
void notes_delta(live_speaker_t speaker, const char *delta, uint32_t from, uint32_t to) {}
static int no_send(void *ctx, const char *json, size_t length) { assert(false); return -1; }

static void check_call(unsigned language)
{
    static const char *const names[] = {"한국어", "English", "日本語", "简体中文", "español"};
    static const char *const hints[] = {"(ko)", "(en)", "(ja)", "(zh)", "(es)"};
    assert(!p4_live_set_language(LANG_COUNT));
    assert(!p4_live_set_language((unsigned)-1));
    assert(p4_live_start() == ESP_OK);
    unsigned next = (language + 1) % LANG_COUNT;
    assert(!p4_live_set_language(next));

    live_config_t config = {
        .instructions = adapter.instructions,
        .responses_model = adapter.responses_model,
        .responses_instructions = adapter.responses_instructions,
        .wake_on_speech = adapter.wake_on_speech,
        .idle_timeout_s = adapter.idle_timeout_s,
        .send = no_send,
    };
    live_session_t *session = NULL;
    char offer[LIVE_MAX_JSON_BYTES];
    assert(live_session_create(&config, &session) == LIVE_OK);
    assert(live_session_offer(session, "v=0\r\n", offer, sizeof(offer)) == LIVE_OK);
    assert(!strstr(offer, sentinel));
    cJSON *root = cJSON_Parse(offer);
    const cJSON *body = cJSON_GetObjectItemCaseSensitive(root, "session");
    const cJSON *delegation = cJSON_GetObjectItemCaseSensitive(body, "delegation");
    const cJSON *responses = cJSON_GetObjectItemCaseSensitive(delegation, "responses");
    const char *voice = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(body, "instructions"));
    const char *backend = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(responses, "instructions"));
    assert(voice && backend && strstr(voice, hints[language]));
    for (unsigned i = 0; i < LANG_COUNT; ++i) {
        assert((strstr(voice, names[i]) != NULL) == (i == language));
        assert((strstr(backend, names[i]) != NULL) == (i == language));
    }
    cJSON_Delete(root);
    assert(live_session_destroy(session) == LIVE_OK);
    p4_live_stop();
    assert(!p4_live_set_language(next)); // Still waiting for the final poll.
    p4_live_poll();
    assert(!p4_live_active());
}

int main(int argc, char **argv)
{
    if (argc > 1) assert(p4_live_set_language(LANG_ES));
    assert(p4_live_init() == ESP_OK);
    assert(p4_live_set_key(sentinel) == ESP_OK);
    busy = true; // Local diagnostic without an active call.
    assert(!p4_live_set_language(LANG_JA));
    busy = false;
    check_call(argc > 1 ? LANG_ES : LANG_KO);
    for (unsigned i = 1; i <= LANG_COUNT; ++i) {
        assert(p4_live_set_language(i % LANG_COUNT));
        check_call(i % LANG_COUNT);
    }
    return 0;
}
