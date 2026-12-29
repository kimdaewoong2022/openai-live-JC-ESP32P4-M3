#include "p4_live.h"
#include "language.h"
#include "p4_notes.h"
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "live_esp32.h"
#include "p4_audio.h"
#include "wifi.h"

// The adapter copies the pointers at init and reads their contents when a call
// starts. Keep the buffers at fixed addresses and change them only while idle.
// Never enable background signaling or automatic retries.
static char api_key[512];
typedef struct {
    char instructions[256];
    char responses[128];
} prompts_t;
static prompts_t prompts;
static const prompts_t languages[LANG_COUNT] = {
    [LANG_KO] = {
        "사용자의 음성은 한국어(ko)입니다. 한국어 존댓말로 자연스럽게 대화하세요. "
        "요청이 없으면 듣기 쉽게 한두 문장으로 간결하게 답하세요.",
        "한국어로 질문에 정확하고 간결하게 답하세요.",
    },
    [LANG_EN] = {
        "The user speaks English (en). Speak naturally in English. "
        "Keep answers to one or two sentences unless asked for more detail.",
        "Answer questions accurately and concisely in English.",
    },
    [LANG_JA] = {
        "ユーザーは日本語(ja)で話します。自然で丁寧な日本語で話してください。"
        "詳しい説明を求められない限り、一、二文で簡潔に答えてください。",
        "質問には日本語で正確かつ簡潔に答えてください。",
    },
    [LANG_ZH] = {
        "用户说普通话(zh)。请用自然的普通话交流，文字使用简体中文。"
        "除非用户要求详细说明，否则请用一两句话简明回答。",
        "请用简体中文准确、简洁地回答问题。",
    },
    [LANG_ES] = {
        "El usuario habla español (es). Habla con naturalidad en español. "
        "Responde en una o dos frases salvo que te pidan más detalles.",
        "Responde a las preguntas en español con precisión y brevedad.",
    },
};
static bool initialized, online, session, listening, standby;
static atomic_bool media_allowed, mic_muted;
static atomic_uint mic_peak, speaker_peak;
static const char *last_result="closed";
static uint32_t revision, network_epoch, session_epoch;
static int64_t idle_deadline;
static const char *stop_reason;
static const int64_t idle_us = 120LL * 1000000;
enum { RESERVE_MS = 300 };
static bool playtest;

static bool media_ready(void)
{
    // Also gate callbacks during a fast Wi-Fi reconnect between control polls.
    // session_epoch is fixed before publishing media_allowed until the SDK joins both workers.
    return atomic_load(&media_allowed) && p4_wifi_epoch() == session_epoch;
}

// Each direction has one audio worker. The UI can only clear its peak, so a
// conditional store suffices without a retry loop or a lock in either callback.
static void measure_peak(atomic_uint *slot, const int16_t *pcm, size_t count)
{
    unsigned peak = 0;
    for (size_t i = 0; i < count; i += 7) {
        int v = pcm[i];  // Widen before taking the magnitude of INT16_MIN.
        unsigned magnitude = (unsigned)(v < 0 ? -v : v);
        if (magnitude > peak) peak = magnitude;
    }
    if (peak > atomic_load_explicit(slot, memory_order_relaxed))
        atomic_store_explicit(slot, peak, memory_order_relaxed);
}

static void reset_peaks(void)
{
    atomic_store_explicit(&mic_peak, 0, memory_order_relaxed);
    atomic_store_explicit(&speaker_peak, 0, memory_order_relaxed);
}

// Apply a small noise floor and compress loud peaks only at the UI rate.
static unsigned level(unsigned peak)
{
    if (peak <= 64) return 0;
    peak -= 64;
    unsigned value = peak * 288u / (peak + 1536u);
    return value > 255 ? 255 : value;
}

void p4_live_levels(unsigned *mic, unsigned *speaker)
{
    unsigned in = atomic_exchange_explicit(&mic_peak, 0, memory_order_relaxed);
    unsigned out = atomic_exchange_explicit(&speaker_peak, 0, memory_order_relaxed);
    bool ready = media_ready();
    if (mic) *mic = ready && !atomic_load(&mic_muted) ? level(in) : 0;
    if (speaker) *speaker = ready ? level(out) : 0;
}

static esp_err_t read_audio(void *ctx, int16_t *pcm, size_t count)
{
    if (!media_ready()) {
        memset(pcm, 0, count * sizeof(*pcm));
        vTaskDelay(pdMS_TO_TICKS((count + 23) / 24));
        return ESP_OK;
    }
    esp_err_t err = p4_audio_read(ctx, pcm, count);
    if (err || !media_ready() || atomic_load(&mic_muted))
        memset(pcm, 0, count * sizeof(*pcm));
    else
        measure_peak(&mic_peak, pcm, count);
    return err;
}

static esp_err_t write_audio(void *ctx, const int16_t *pcm, size_t count)
{
    // Account for every sample on the actual DAC clock. Returning success
    // without a write silently consumes the reserve while waiting for active.
    // Also keeps offline jitter tests silent even with a connected speaker.
    if (!media_ready()) return p4_audio_silence(ctx, count);
    esp_err_t err = p4_audio_write(ctx, pcm, count);
    if (!err && media_ready()) measure_peak(&speaker_peak, pcm, count);
    return err;
}

esp_err_t p4_live_init(void)
{
    if (initialized) return ESP_ERR_INVALID_STATE;
    if (!prompts.instructions[0]) prompts = languages[LANG_KO];
    // Server event payloads may contain user text. Only publish the locally
    // selected states and numeric counters below.
    esp_log_level_set("LiveVoice", ESP_LOG_NONE);
    static const live_esp32_config_t config = {
        .api_key = api_key,
        .responses_model = "gpt-6-luna",
        .responses_instructions = prompts.responses,
        .instructions = prompts.instructions,
        .wake_on_speech = true,
        .idle_timeout_s = 30,
        .audio_open = p4_audio_open,
        .audio_close = p4_audio_close,
        .read = read_audio,
        .write = write_audio,
        .playout_buffer_ms = RESERVE_MS,
        .output_starvations = p4_audio_starvations,
        .transcript_delta = notes_delta,
    };
    esp_err_t err = live_esp32_init(&config);
    initialized = err == ESP_OK;
    return err;
}

bool p4_live_active(void)
{
    if (session || playtest) return true;
    if (!initialized) return false;
    live_esp32_status_t s;
    live_esp32_status(&s);
    return s.busy;
}

bool p4_live_testing(void) { return playtest; }

esp_err_t p4_live_playtest(unsigned hold, bool baseline, unsigned loss)
{
    if (!initialized || p4_live_active() || atomic_load(&media_allowed))
        return ESP_ERR_INVALID_STATE;
    esp_err_t err=live_esp32_test_hold(hold,baseline ? 120 : RESERVE_MS,loss);
    playtest=err==ESP_OK;
    return err;
}

// Read-only. No remote text, keys, addresses, identifiers or PCM on USB.
void p4_live_health(void)
{
    live_esp32_status_t s={0};
    if (initialized) live_esp32_status(&s);
    unsigned ps=0, losses=0, reason=0;
    p4_wifi_health(&ps,&losses,&reason);
    printf("P4 HEALTH ps=%u losses=%u wifi_reason=%u dma_empty=%u rebuff=%u waits=%u "
           "gap_ms=%u late=%u missing=%u full=%u reordered=%u udp_errors=%u udp_errno=%d "
           "fail_line=%u flags=%u age_ms=%u poll_us=%u slow=%u rx_us=%u send_us=%u "
           "extra=%u recovered=%u tx_drop=%u rx_drop=%u send_err=%u test=%u repair=%u\n",
           ps,losses,reason,(unsigned)s.speaker_dma_empty_events,
           (unsigned)s.playout_rebuffers,(unsigned)s.playback_wait_timeouts,
           (unsigned)s.rx_gap_ms,(unsigned)s.rx_late,(unsigned)s.rx_lost,
           (unsigned)s.rx_full,(unsigned)s.rx_reordered,(unsigned)s.udp_errors,
           (int)s.udp_errno,(unsigned)s.failure_line,(unsigned)s.failure_flags,
           (unsigned)s.failure_age_ms,(unsigned)s.control_cycle_max_us,
           (unsigned)s.control_cycle_over_20ms,(unsigned)s.rx_queue_age_max_us,
           (unsigned)s.peer_send_max_us,(unsigned)s.extra_polls,
           (unsigned)s.send_recovered,(unsigned)s.tx_queue_drops,
           (unsigned)s.rx_queue_drops,(unsigned)s.send_errors,(unsigned)playtest,
           (unsigned)s.repaired_frames);
}

bool p4_live_has_key(void)
{
    return api_key[0] != 0;
}

bool p4_live_set_language(unsigned language)
{
    if (language >= LANG_COUNT || p4_live_active()) return false;
    prompts = languages[language];
    return true;
}

esp_err_t p4_live_set_key(const char *key)
{
    if (p4_live_active()) return ESP_ERR_INVALID_STATE;
    size_t n = key ? strnlen(key, sizeof(api_key)) : 0;
    if (n && (n < 16 || n == sizeof(api_key))) return ESP_ERR_INVALID_ARG;
    for (size_t i = 0; i < n; ++i)
        if ((unsigned char)key[i] < '!' || (unsigned char)key[i] > '~')
            return ESP_ERR_INVALID_ARG;
    volatile char *wipe = api_key;
    for (size_t i = 0; i < sizeof(api_key); ++i) wipe[i] = 0;
    if (n) memcpy(api_key, key, n);
    return ESP_OK;
}

esp_err_t p4_live_check(void)
{
    if (!initialized || p4_live_active()) return ESP_ERR_INVALID_STATE;
    esp_err_t err = live_esp32_peer_test();
    if (err != ESP_OK) return err;
    const int64_t deadline = esp_timer_get_time() + 15000000;
    do {
        vTaskDelay(pdMS_TO_TICKS(20));
        live_esp32_status_t s;
        live_esp32_status(&s);
        if (!s.busy)
            return !strcmp(s.status, "Peer lifecycle test passed") ? ESP_OK : ESP_FAIL;
    } while (esp_timer_get_time() < deadline);
    return ESP_ERR_TIMEOUT;
}

static void network_update(void)
{
    uint32_t epoch = p4_wifi_epoch();
    bool ready = p4_wifi_ready();
    if (ready != online || epoch != network_epoch) {
        network_epoch = epoch;
        online = ready;
        live_esp32_network_changed(online);
    }
}

esp_err_t p4_live_start(void)
{
    if (!initialized || !p4_live_has_key() || p4_live_active()) return ESP_ERR_INVALID_STATE;
    network_update();
    if (!online) return ESP_ERR_INVALID_STATE;
    session_epoch = network_epoch;
    notes_begin((uint32_t)(esp_timer_get_time()/1000));
    esp_err_t err = live_esp32_start();
    if (err != ESP_OK) { notes_discard(); return err; }
    session = true;
    reset_peaks();
    atomic_store(&mic_muted,false);
    listening = standby = false;
    stop_reason = NULL;
    revision = 0;
    idle_deadline = esp_timer_get_time() + idle_us;
    return ESP_OK;
}

static void request_stop(const char *reason)
{
    if (!session || stop_reason) return;
    notes_stop((uint32_t)(esp_timer_get_time()/1000));
    atomic_store(&media_allowed, false);
    reset_peaks();
    stop_reason = reason;
    live_esp32_stop();
}

void p4_live_mute(bool mute)
{
    if (!session || stop_reason || !listening) return;
    atomic_store(&mic_muted,mute);
    atomic_store_explicit(&mic_peak, 0, memory_order_relaxed);
    live_esp32_mute(mute);
}
bool p4_live_muted(void) { return atomic_load(&mic_muted); }
bool p4_live_ending(void) { return session && stop_reason; }
const char *p4_live_result(void) { return last_result; }

void p4_live_stop(void)
{
    if (playtest) { live_esp32_stop(); return; }
    request_stop("stop");
}

// Never forward status strings, IDs, captions or remote payloads verbatim.
static const char *result(const live_esp32_status_t *s)
{
    if (stop_reason) return stop_reason;
    if (s->finalized) return "closed";
    static const struct { const char *text, *code; } errors[] = {
        {"Live request failed (HTTP 401)", "auth"},
        {"Live request failed (HTTP 403)", "forbidden"},
        {"Live request failed (HTTP 429)", "limit"},
        {"Check Live model access", "model"},
        {"Live API error - see USB log", "api"},
        {"Audio is busy or unavailable", "audio"},
        {"Microphone read failed", "mic"},
        {"Speaker write failed", "speaker"},
        {"Opus initialization failed", "opus"},
        {"Opus encode failed", "encode"},
        {"Opus decode failed", "decode"},
        {"Session startup timed out", "timeout"},
        {"WebRTC disconnected", "disconnected"},
        {"Live data channel closed", "channel"},
        {"Peer runtime initialization failed", "peer"},
        {"Could not create WebRTC offer", "offer"},
        {"SDP answer rejected", "answer"},
    };
    for (size_t i = 0; i < sizeof(errors) / sizeof(errors[0]); ++i)
        if (!strcmp(s->status, errors[i].text)) return errors[i].code;
    if (!strncmp(s->status, "Live request failed", 19)) return "http";
    return "unfinalized";
}

void p4_live_poll(void)
{
    if (!initialized) return;
    network_update();
    if (playtest) {
        live_esp32_status_t test;
        live_esp32_status(&test);
        if (!test.busy) {
            playtest=false;
            printf("P4 PLAYTEST ok=%u target=%u rx=%u played=%u dropped=%u waits=%u rebuff=%u dma=%u repair=%u\n",
                   !strcmp(test.status,"Receive-jitter test complete"),
                   (unsigned)test.playout_target_ms,(unsigned)test.received_packets,
                   (unsigned)test.played_samples,(unsigned)test.dropped_packets,
                   (unsigned)test.playback_wait_timeouts,(unsigned)test.playout_rebuffers,
                   (unsigned)test.speaker_dma_empty_events,(unsigned)test.repaired_frames);
            fflush(stdout);
        }
        return;
    }
    if (!session) return;
    live_esp32_status_t s;
    live_esp32_status(&s);
    if (!s.busy) {
        atomic_store(&media_allowed, false);
        reset_peaks();
        session = false;
        notes_finish((uint32_t)(esp_timer_get_time()/1000));
        last_result=result(&s);
        p4_live_health();
        printf("P4 LIVE end=%s finalized=%d tx=%u rx=%u played=%u dropped=%u\n",
               last_result, s.finalized, (unsigned)s.sent_packets, (unsigned)s.received_packets,
               (unsigned)s.played_samples, (unsigned)s.dropped_packets);
        fflush(stdout);
        return;
    }
    if (!online || session_epoch != network_epoch) request_stop("offline");
    if (stop_reason) return;
    int64_t now = esp_timer_get_time();
    if (s.active && (!listening || standby != s.standby)) {
        if (!listening) idle_deadline = now + idle_us;
        listening = true;
        standby = s.standby;
        atomic_store(&media_allowed, true);
        printf("P4 LIVE active=1 standby=%d\n", standby);
        fflush(stdout);
    }
    if (s.transcript_has_text && s.transcript_revision != revision) {
        revision = s.transcript_revision;
        idle_deadline = now + idle_us;
    }
    if (now >= idle_deadline) request_stop("idle");
}
