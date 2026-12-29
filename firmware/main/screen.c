// Single UI/control owner. The renderer never receives a stored full key or password.
#include <stdio.h>
#include <string.h>
#include "screen.h"
#include "ui.h"
#include "ui_text.h"
#include "wifi.h"
#include "p4_panel.h"
#include "p4_live.h"
#include "p4_notes.h"
#include "p4_audio.h"
#include "p4_phone.h"
#include "live_esp32.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

extern const uint8_t bitmap[] asm("_binary_font_bin_start");
extern const uint16_t orbs[] asm("_binary_orb_bin_start");

static ui_t *state;
#define ui (*state)
static bool display, joining, *saved, in_call;
static live_settings_t *profile, persisted;
static unsigned *volume, taps;
static uint32_t connect_at, last_refresh, started, transcript;
static int px, py;
static uint32_t motion_at, avg_cost_us, motion_frames, motion_skips, max_cost_us;
static uint64_t motion_cost_us;
static bool was_compact, benchmark_paused;
static uint32_t benchmark_at;
// Per call. Count only changed captions successfully submitted to the panel.
// One panel update may contain multiple deltas, indexed by the last speaker.
static struct {
    int64_t pending_at;
    uint32_t submitted, user, ai, max_us;
} captions_perf;
static uint32_t millis(void) { return (uint32_t)(esp_timer_get_time()/1000); }
bool screen_ready(void) { return display; }
bool screen_touch(void) { return display && ui.touch_ok; }
unsigned screen_page(void) { return state?ui.page:HOME; }
unsigned screen_taps(void) { return taps; }
unsigned screen_language(void) { return state ? ui.language : LANG_KO; }
bool screen_busy(void)
{
    return display && (ui.export_panel || joining || ui.wifi.scanning || ui.page>=WIFI_PASSWORD);
}

static bool submit(bool optional)
{
    if (!display || ui.bottom<=ui.top) return false;
    esp_err_t rc=optional ? p4_panel_draw_tiles(ui.pixels,ui.motion_dirty)
                          : p4_panel_draw_rows(ui.pixels,ui.top,ui.bottom,false);
    if (!optional && captions_perf.pending_at && rc==ESP_OK && ui.page==CHAT) {
        uint32_t cost=(uint32_t)(esp_timer_get_time()-captions_perf.pending_at);
        if (cost>captions_perf.max_us) captions_perf.max_us=cost;
        captions_perf.submitted=ui.captions.revision;
        if (ui.captions.last_speaker==LIVE_SPEAKER_USER) ++captions_perf.user;
        else ++captions_perf.ai;
        captions_perf.pending_at=0;
    }
    if (rc!=ESP_OK && rc!=ESP_ERR_NOT_FINISHED) {
        printf("P4 DISPLAY draw_error=1\n");
        display=false;
        if (in_call) p4_live_stop();
        p4_phone_cancel(&ui);
    }
    ui.top=HEIGHT;
    ui.bottom=0;
    return rc==ESP_OK;
}

static void flush(void) { (void)submit(false); }

// Counters only, no samples, levels, text or credentials on the USB console.
void screen_motion_stats(void)
{
    TaskStatus_t st={0};
    vTaskGetInfo(NULL,&st,pdFALSE,eRunning);
    printf("P4 MOTION on=%u clock_us=%llu task_us=%u drawn=%u skipped=%u elapsed_us=%llu max_us=%u cache=%u\n",
        display && !ui.motion_off && !benchmark_paused,(unsigned long long)esp_timer_get_time(),
        (unsigned)st.ulRunTimeCounter,(unsigned)motion_frames,(unsigned)motion_skips,
        (unsigned long long)motion_cost_us,(unsigned)max_cost_us,
        state && ui.motion_bg ? (unsigned)(UI_MOTION_PIXELS*sizeof(uint16_t)):0);
}

// Read-only, on request. No speech, caption text, identifiers or credentials.
// FreeRTOS uses 32-bit ESP_TIMER microseconds here. Sample deltas on the host.
void screen_perf_stats(void)
{
    live_esp32_status_t s;
    live_esp32_status(&s);
    TaskStatus_t st={0};
    vTaskGetInfo(NULL,&st,pdFALSE,eRunning);
    unsigned a=(unsigned)ulTaskGetIdleRunTimeCounterForCore(0);
    unsigned b=(unsigned)ulTaskGetIdleRunTimeCounterForCore(1);
    unsigned long long us=(unsigned long long)esp_timer_get_time();
    printf("P4 PERF us=%llu idle_a=%u idle_b=%u ui=%u on=%u busy=%u live=%u standby=%u "
           "frames=%u skip=%u render=%llu tx=%u rx=%u played=%u drops=%u waits=%u rebuff=%u "
           "target=%u source=%u shown=%u user=%u ai=%u paint=%u lcd=%u touch=%u page=%u\n",
           us,a,b,(unsigned)st.ulRunTimeCounter,
           display && !ui.motion_off && !benchmark_paused,s.busy,
           s.active && in_call && !p4_live_ending(),s.standby,
           (unsigned)motion_frames,(unsigned)motion_skips,(unsigned long long)motion_cost_us,
           (unsigned)s.sent_packets,(unsigned)s.received_packets,(unsigned)s.played_samples,
           (unsigned)s.dropped_packets,(unsigned)s.playback_wait_timeouts,
           (unsigned)s.playout_rebuffers,(unsigned)s.playout_target_ms,
           (unsigned)s.transcript_revision,(unsigned)captions_perf.submitted,
           (unsigned)captions_perf.user,(unsigned)captions_perf.ai,(unsigned)captions_perf.max_us,
           screen_ready(),screen_touch(),screen_page());
}

bool screen_motion_set(bool enabled)
{
    if (!display || ui.page!=HOME || in_call || ui.pressed) return false;
    // USB benchmark pauses only. Never override a physical preference or
    // leave motion turned off if the host disconnects during measurement.
    if (ui.motion_off) return false;
    benchmark_paused=!enabled;
    benchmark_at=millis();
    avg_cost_us=0;
    return true;
}

static void refresh_profile(void)
{
    guition_wifi_t *w=&ui.wifi;
    ++w->revision;
    w->key_flash=true;
    w->has_key=p4_live_has_key();
    w->saved=profile->ssid[0] && !strcmp(profile->ssid,persisted.ssid) &&
             !strcmp(profile->password,persisted.password);
    ui.key_saved=w->has_key && !strcmp(profile->key,persisted.key);
    memset(ui.key_tail,0,sizeof(ui.key_tail));
    size_t len=strlen(profile->key);
    if (len>=4) memcpy(ui.key_tail,profile->key+len-4,4);
    memcpy(w->ssid,profile->ssid,sizeof(w->ssid));
    memcpy(w->saved_ssid,persisted.ssid,sizeof(w->saved_ssid));
    ui.volume=*volume;
    ui.language=profile->language;
}

void screen_sync(bool wrote_settings)
{
    if (wrote_settings) persisted=*profile;
    if (!display) return;
    refresh_profile();
    ui_render(&ui);
}

void screen_init(live_settings_t *current, bool *stored, unsigned *vol, bool sdk)
{
    profile=current;
    saved=stored;
    volume=vol;
    state=heap_caps_calloc(1,sizeof(*state),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if (!state) return;
    ui.font=bitmap;
    ui.orbs=orbs;
    ui.sdk=sdk?PASSED:FAILED;
    if (*saved) persisted=*profile;
    connect_at=millis();
    ui.pixels=heap_caps_malloc(SIDE*HEIGHT*sizeof(uint16_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    // Static UI remains usable if the optional cache is unavailable.
    ui.motion_bg=heap_caps_malloc(UI_MOTION_PIXELS*sizeof(uint16_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    esp_err_t rc=ui.pixels ? p4_panel_init() : ESP_ERR_NO_MEM;
    display=rc==ESP_OK && p4_panel_width()==SIDE && p4_panel_height()==HEIGHT;
    ui.touch_ok=p4_panel_touch_ready();
    if (display) {
        ui.net=profile->ssid[0]?JOINING:UNSET;
        screen_sync(false);
        flush();
    }
    printf("P4 UI lcd=%d touch=%d init=%d\n",display,ui.touch_ok,(int)rc);
}

static bool save_profile(const live_settings_t *next)
{
    bool any=next->key[0] || next->ssid[0] || next->language!=LANG_KO;
    esp_err_t rc=any ? settings_save(next) : settings_erase();
    if (rc!=ESP_OK) return false;
    persisted=*next;
    *saved=any;
    return true;
}

// Update only the selected credential. Never implicitly persist temporary USB values.
static bool store(bool network, const char *key)
{
    live_settings_t next=persisted;
    if (network) {
        memcpy(next.ssid,profile->ssid,sizeof(next.ssid));
        memcpy(next.password,profile->password,sizeof(next.password));
    } else {
        memset(next.key,0,sizeof(next.key));
        if (key) memcpy(next.key,key,strlen(key));
    }
    bool ok=save_profile(&next);
    explicit_bzero(&next,sizeof(next));
    return ok;
}

static void select_language(void)
{
    bool applied=ui.touch_ok && !in_call && !notes_transferring() &&
                 p4_live_set_language(ui.language);
    live_settings_t next=persisted;
    next.language=ui.language;
    ui.language_error=!applied || !save_profile(&next);
    if (ui.language_error) {
        ui.language=profile->language;
        if (applied) (void)p4_live_set_language(profile->language);
    } else {
        profile->language=ui.language;
    }
    explicit_bzero(&next,sizeof(next));
    ui_render(&ui);
}

static void connect_wifi(uint32_t now)
{
    const char *pass=ui.password;
    if (!*pass && !strcmp(ui.ssid,persisted.ssid)) pass=persisted.password;
    esp_err_t rc=p4_wifi_connect(ui.ssid,pass);
    if (rc==ESP_OK) {
        memset(profile->ssid,0,sizeof(profile->ssid));
        memset(profile->password,0,sizeof(profile->password));
        strcpy(profile->ssid,ui.ssid);
        strcpy(profile->password,pass);
        joining=true;
        connect_at=now;
        ui.net=JOINING;
        ui.wifi.save_error=false;
        refresh_profile();
    }
    ui_wifi_submitted(&ui,rc==ESP_OK);
}

static void update_wifi(uint32_t now)
{
    bool redraw=false;
    if (ui.wifi.scanning) {
        p4_ap_t found[P4_SCAN_MAX];
        unsigned count=0;
        esp_err_t rc=p4_scan_read(found,&count);
        if (rc!=ESP_ERR_NOT_FINISHED) {
            guition_wifi_t *w=&ui.wifi;
            w->count=0;
            for(unsigned i=0;i<count && w->count<GUITION_MAX_AP;i++) {
                if (!found[i].supported) continue;
                guition_ap_t *ap=&w->aps[w->count++];
                memcpy(ap->ssid,found[i].ssid,sizeof(ap->ssid));
                ap->rssi=found[i].rssi;
            }
            w->scanning=false;
            w->scan_error=rc!=ESP_OK;
            ++w->revision;
            redraw=true;
        }
    }
    bool connected=p4_wifi_connected();
    bool expired=now-connect_at>30000;
    if (joining && (connected || expired)) {
        joining=false;
        if (connected) {
            ui.wifi.save_error=!store(true,NULL);
            refresh_profile();
        } else p4_wifi_disconnect();
        redraw=true;
    }
    ui_net_t net=!profile->ssid[0]?UNSET:p4_wifi_ready()?READY:connected?
                 (expired?CLOCK_ERROR:SYNCING):(expired?OFFLINE:JOINING);
    if (net!=ui.net) {
        ui.net=net;
        ++ui.wifi.revision;
        redraw=true;
    }
    if (redraw && (ui.page==HOME || ui.page==SETTINGS || ui.page==WIFI_LIST || ui.page==API_KEYS ||
                   (ui.page==CHAT && ui.call==INTERRUPTED && ui.retryable)))
        ui_render(&ui);
}

static void update_call(uint32_t now)
{
    if (p4_live_testing()) return;
    const bool active=p4_live_active();
    if (!active && !in_call) return;
    live_esp32_status_t st;
    live_esp32_status(&st);
    bool redraw=false;
    if (!in_call) {
        in_call=true;
        memset(&captions_perf,0,sizeof(captions_perf));
        started=now;
        ui.page=CHAT;
        ui.export_panel=false;
        ui.export_full=false;
        ui.call=STARTING;
        ui.retryable=false;
        ui.notice=NULL;
        ui.offset=ui.max_offset=0;
        ui.duration=0;
        if (ui.pressed) ui.stroke=true;
        memset(&ui.captions,0,sizeof(ui.captions));
        transcript=st.transcript_revision;
        redraw=true;
    }
    bool text_changed=st.transcript_revision!=transcript;
    if (text_changed) {
        int64_t fetched=esp_timer_get_time();
        live_esp32_transcripts(&ui.captions);
        transcript=ui.captions.revision;
        captions_perf.pending_at=ui.captions.count ? fetched : 0;
    }
    if (!active) {
        const char *reason=p4_live_result();
        bool normal=!strcmp(reason,"closed") || !strcmp(reason,"stop") || !strcmp(reason,"idle");
        ui.call=normal?FINISHED:INTERRUPTED;
        ui.retryable=!strcmp(reason,"disconnected") || !strcmp(reason,"channel") ||
                     !strcmp(reason,"offline") || !strcmp(reason,"timeout");
        ui.notice=!strcmp(reason,"idle")?ui_text(ui.language, TXT_CONTROL_IDLE_NOTICE):
            ui.retryable?ui_text(ui.language, TXT_CONTROL_DISCONNECT_NOTICE):
            normal?NULL:!strcmp(reason,"auth")?ui_text(ui.language, TXT_CONTROL_CHECK_API_KEY):
            !strcmp(reason,"forbidden") || !strcmp(reason,"model")?ui_text(ui.language, TXT_CONTROL_CHECK_MODEL):
            !strcmp(reason,"limit")?ui_text(ui.language, TXT_CONTROL_CHECK_LIMIT):
            ui_text(ui.language, TXT_CONTROL_CHECK_NETWORK);
        in_call=false;
        ui.export_state=notes_state(false);
        ui.export_partial=notes_partial();
        if (ui.pressed) ui.stroke=true;
        redraw=true;
    } else {
        call_t next=p4_live_ending()?ENDING:!st.active?STARTING:p4_live_muted()?MUTED_MIC:LISTENING;
        bool time_changed=ui.duration!=(now-started)/1000;
        ui.duration=(now-started)/1000;
        if (next!=ui.call || st.standby!=ui.standby) {
            ui.call=next;
            ui.standby=st.standby;
            redraw=true;
        }
        if (!redraw && text_changed) ui_captions(&ui);
        if (!redraw && time_changed) ui_chat_time(&ui);
    }
    if (redraw) ui_render(&ui);
}

static void dispatch(action_t action, uint32_t now)
{
    switch (action) {
    case NONE: break;
    case SET_LANGUAGE: select_language(); break;
    case EXPORT_NOTES:
        if (ui.export_panel && ui.touch_ok && !in_call && !p4_live_active() &&
                (ui.page==SETTINGS || (ui.page==CHAT &&
                   (ui.call==FINISHED || ui.call==INTERRUPTED))))
            notes_export(ui.page==SETTINGS,ui.export_full,ui.export_hex,ui.language);
        break;
    case CANCEL_NOTES:
        notes_cancel();
        break;
    case VOLUME_CHANGE:
        *volume=ui.volume;
        p4_volume(*volume);
        break;
    case CALL:
        if (!ui.touch_ok || p4_live_active() || notes_transferring() || !p4_wifi_ready()) break;
        if (ui.page!=HOME && !(ui.page==CHAT && ui.call==INTERRUPTED && ui.retryable)) break;
        if (p4_live_start()==ESP_OK) update_call(now);
        else {
            ui.page=CHAT;
            ui.call=INTERRUPTED;
            ui.retryable=false;
            ui.notice=ui_text(ui.language, TXT_CONTROL_CHECK_WIFI_KEY);
            ui_render(&ui);
        }
        break;
    case HANG_UP:
        p4_live_stop();
        update_call(now);
        break;
    case MUTE_MIC: case UNMUTE_MIC:
        p4_live_mute(action==MUTE_MIC);
        update_call(now);
        break;
    case SCAN_WIFI:
        ui.wifi.scanning=p4_scan_start()==ESP_OK;
        ui.wifi.scan_error=!ui.wifi.scanning;
        ++ui.wifi.revision;
        ui_render(&ui);
        break;
    case JOIN_WIFI: connect_wifi(now); break;
    case FORGET_WIFI: {
        live_settings_t prior=*profile;
        memset(profile->ssid,0,sizeof(profile->ssid));
        explicit_bzero(profile->password,sizeof(profile->password));
        ui.wifi.save_error=!store(true,NULL);
        if (ui.wifi.save_error) *profile=prior;
        else {
            joining=false;
            p4_wifi_disconnect();
            ui.net=UNSET;
        }
        explicit_bzero(&prior,sizeof(prior));
        screen_sync(false);
        break;
    }
    case START_QR: (void)p4_phone_start(&ui); break;
    case STOP_QR: p4_phone_cancel(&ui); break;
    case SAVE_KEY: case DELETE_KEY: case SAVE_USB_KEY: {
        const char *key=action==DELETE_KEY ? NULL : action==SAVE_USB_KEY ? profile->key : ui.key_input;
        bool ok=!p4_live_active() && p4_live_set_key(key)==ESP_OK;
        if (ok) {
            ok=store(false,key);
            if (ok) memcpy(profile->key,persisted.key,sizeof(profile->key));
            else (void)p4_live_set_key(profile->key);
        }
        refresh_profile();
        ui_key_done(&ui,ok);
        break;
    }
    case PLAY_TONE:
        if (p4_live_active()) break;
        ui.tone=TONE_PLAYING;
        ui_render(&ui);
        flush();
        ui.tone=p4_audio_test()==ESP_OK?TONE_SENT:TONE_ERROR;
        ui_render(&ui);
        break;
    }
}

// Gestures and real captions have priority. Drop rather than catch up if
// audio or the display is busy. No timer task or frame queue.
static void animate(uint32_t now)
{
    bool home=ui.page==HOME && !in_call;
    bool chat=ui.page==CHAT && in_call && (ui.call==LISTENING || ui.call==MUTED_MIC);
    if (benchmark_paused && (ui.pressed || !home || now-benchmark_at>=62000))
        benchmark_paused=false;
    if (ui.motion_off || benchmark_paused || ui.pressed || (!home && !chat)) return;
    bool compact=chat && (ui.captions.count || ui.call==MUTED_MIC);
    if (compact!=was_compact) {
        avg_cost_us=0;
        was_compact=compact;
    }
    // Target ~5% of one core at home and ~3% in a call. Elapsed time
    // also includes preemption and DMA sync.
    uint32_t interval=home ? 62 : 90;
    uint32_t adaptive=avg_cost_us/(home ? 50u : 30u);
    if (adaptive>interval) interval=adaptive;
    if (now-motion_at<interval) return;
    bool mandatory=ui.bottom>ui.top;
    if (mandatory && !compact) return;
    motion_at=now;
    unsigned mic=0, speaker=0;
    int64_t start=esp_timer_get_time();
    if (chat) p4_live_levels(&mic,&speaker);
    if (!ui_animate(&ui,now,mic,speaker)) return;
    // The regular flush already handles mandatory caption updates.
    bool sent=mandatory || submit(true);
    uint32_t cost=(uint32_t)(esp_timer_get_time()-start);
    motion_cost_us+=cost;
    if (cost>max_cost_us) max_cost_us=cost;
    if (sent) ++motion_frames; else ++motion_skips;
    if (cost>18000) cost=18000;
    avg_cost_us=avg_cost_us ? (avg_cost_us*7+cost)/8 : cost;
}

void screen_poll(void)
{
    if (!display) return;
    uint32_t now=millis();
    if (now-last_refresh>=72) {
        last_refresh=now;
        update_wifi(now);
        update_call(now);
        p4_phone_poll(&ui,now);
        ui_tick(&ui,now);
    }
    if (ui.page==SETTINGS || (ui.page==CHAT && (ui.call==FINISHED || ui.call==INTERRUPTED))) {
        export_state_t state_now=notes_state(ui.page==SETTINGS);
        unsigned progress=notes_progress();
        if (state_now!=ui.export_state || (ui.export_panel && state_now==EXPORT_SENDING &&
                progress!=ui.export_progress)) {
            ui.export_state=state_now;
            ui.export_partial=ui.page==CHAT && notes_partial();
            ui.export_progress=progress;
            ui_export_bar(&ui);
        }
    }
    bool down=p4_panel_touch(&px,&py);
    if (ui.touch_ok!=p4_panel_touch_ready()) {
        ui.touch_ok=p4_panel_touch_ready();
        if (!ui.touch_ok) {
            if (in_call) p4_live_stop();
            notes_cancel();
            ui.export_panel=false;
            ui.pressed=false;
            p4_phone_cancel(&ui);
            if (ui.page==API_QR || ui.page==API_CERT) ui_key_done(&ui,false);
        }
        ui_render(&ui);
    }
    if (ui.touch_ok && (down || ui.pressed)) {
        if (!down) taps++;
        bool leaving=ui.page==CHAT && !in_call;
        bool was_panel=ui.export_panel;
        dispatch(ui_input(&ui,px,py,down,now),now);
        if (was_panel && !ui.export_panel) notes_cancel();
        if (leaving && ui.page!=CHAT) notes_discard();
    }
    animate(now);
    flush();
}
