// Host-only touch regressions and previews. All test data is synthetic.
#include "ui.h"
#include "ui_text.h"
#include "pairing_qr.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *out;
static uint16_t pixels[SIDE * HEIGHT], art[3 * 340 * 246];
static uint8_t font[6 * 1024 * 1024];
static ui_t ui;
static uint16_t motion_cache[UI_MOTION_PIXELS];
static uint32_t now;

static size_t load(const char *name, void *data, size_t capacity)
{
    FILE *fp = fopen(name, "rb");
    assert(fp);
    size_t n = fread(data, 1, capacity, fp);
    assert(n > 0 && fgetc(fp) == EOF && !ferror(fp));
    assert(!fclose(fp));
    return n;
}

static void save(const char *name)
{
    assert(!ui.reveal && ui.top >= 0 && ui.bottom <= HEIGHT);
    char path[1024];
    int n = snprintf(path, sizeof(path), "%s/%s.ppm", out, name);
    assert(n > 0 && n < (int)sizeof(path));
    FILE *fp = fopen(path, "wb");
    assert(fp);
    fprintf(fp, "P6\n%d %d\n255\n", SIDE, HEIGHT);
    for (int y = 0; y < HEIGHT; ++y) {
        uint8_t line[SIDE * 3];
        for (int x = 0; x < SIDE; ++x) {
            uint16_t c = pixels[y * SIDE + x];
            line[3*x] = (c >> 11) * 255 / 31;
            line[3*x+1] = ((c >> 5) & 63) * 255 / 63;
            line[3*x+2] = (c & 31) * 255 / 31;
        }
        assert(fwrite(line, 1, sizeof(line), fp) == sizeof(line));
    }
    assert(!fclose(fp));
}

static action_t tap(int x, int y)
{
    action_t down = ui_input(&ui, x, y, true, now += 30);
    action_t up = ui_input(&ui, x, y, false, now += 60);
    assert(down == NONE || up == NONE || down == up);
    return down == NONE ? up : down;
}

static void wiped(const char *field, size_t n)
{
    for (size_t i = 0; i < n; ++i) assert(!field[i]);
}

static void test_wifi(void)
{
    assert(tap(240, 185) == SCAN_WIFI && ui.page == WIFI_LIST);
    ui.wifi.scanning = true;
    assert(tap(185, 225) == NONE && ui.page == WIFI_LIST);
    ui.wifi.scanning = false;
    ui.wifi.scan_error = true;
    ui_render(&ui);
    assert(tap(380, 45) == SCAN_WIFI);
    ui.wifi = (guition_wifi_t){
        .aps = {{"Studio 2.4G", -40}, {"우리집 Wi-Fi", -48}, {"Maple", -57},
                {"거실 공유기", -63}, {"Atelier", -69}, {"Library", -73},
                {"Guest 2G", -79}, {"WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", -87}},
        .revision = 1, .count = 8, .key_flash = true
    };
    ui_render(&ui);
    save("wifi");
    // A scan completing under a finger must never select a different network.
    assert(ui_input(&ui, 185, 225, true, ++now) == NONE);
    ++ui.wifi.revision;
    assert(ui_input(&ui, 185, 225, false, ++now) == NONE && ui.page == WIFI_LIST);
    tap(396, 737);
    assert(ui.wifi_page == 1);
    tap(185, 225);
    assert(ui.page == WIFI_PASSWORD && strlen(ui.ssid) == 32);
    tap(33, 440);
    ui_tick(&ui, now += 120001);
    assert(ui.page == WIFI_LIST);
    wiped(ui.password, sizeof(ui.password));
    tap(76, 737);
    assert(ui.wifi_page == 0);
    tap(185, 225);
    assert(ui.page == WIFI_PASSWORD && !strcmp(ui.ssid, "Studio 2.4G"));
    tap(33, 440);  // q
    tap(44, 632);  // shift
    tap(56, 536);  // A
    tap(44, 632);
    tap(180, 728); // space
    tap(55, 728);  // symbols
    tap(39, 344);  // !
    tap(55, 728);
    assert(!strcmp(ui.password, "qA !"));
    assert(tap(370, 728) == NONE);
    for (int i = 0; i < 5; ++i) tap(33 + 46 * i, 344);
    tap(435, 632);
    assert(!strcmp(ui.password, "qA !1234"));
    save("keyboard");
    tap(415, 194);
    assert(ui.reveal);
    ui_tick(&ui, now += 5001);
    assert(!ui.reveal && tap(370, 728) == JOIN_WIFI);
    ui_wifi_submitted(&ui, true);
    wiped(ui.password, sizeof(ui.password));

    ui.net = READY;
    ui.wifi.saved = true;
    strcpy(ui.wifi.ssid, ui.ssid);
    strcpy(ui.wifi.saved_ssid, ui.ssid);
    ui_render(&ui);
    save("wifi-saved");
    tap(185, 225);
    assert(ui.page == WIFI_PASSWORD && !*ui.password && tap(370, 728) == JOIN_WIFI);
    ui_wifi_submitted(&ui, true);
    tap(400, 119);
    assert(ui.page == WIFI_FORGET);
    assert(tap(120, 737) == NONE && ui.page == WIFI_LIST);
    tap(44, 44);
    assert(ui.page == SETTINGS);
}

static void test_keys(void)
{
    assert(tap(225, 305) == NONE && ui.page == API_KEYS);
    ui.net = OFFLINE;
    assert(tap(235, 310) == NONE && ui.page == API_KEYS);
    ui.net = READY;
    ui_render(&ui);
    save("api-keys");

    assert(tap(235, 310) == START_QR && ui.page == API_QR);
    // TEST-NET-1, never a real setup URL. No HTTP request is performed.
    static uint8_t qr[PAIRING_QR_SIDE * PAIRING_QR_SIDE];
    ui.qr_size = pairing_qr_encode("https://192.0.2.123/#0123456789abcdef0123456789abcdef", qr);
    assert(ui.qr_size == PAIRING_QR_SIDE);
    ui.qr = qr;
    ui.qr_seconds = 283;
    strcpy(ui.cert_hex, "85E71A437123C5AE56315DF79812E0086CBFC578CA40F22F33BD6DCEB9419D7A");
    ui_render(&ui);
    // The 33 × 33 QR must be crisp with an unbroken four-cell white margin.
    const int pitch = 400 / (PAIRING_QR_SIDE + 8);
    const int size = (PAIRING_QR_SIDE + 8) * pitch;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            unsigned u = x / pitch - 4, v = y / pitch - 4;
            bool black = u < PAIRING_QR_SIDE && v < PAIRING_QR_SIDE && qr[v * PAIRING_QR_SIDE + u];
            assert(pixels[(349 - size / 2 + y) * SIDE + (SIDE - size) / 2 + x] ==
                   (black ? 0 : 0xffff));
        }
    }
    save("api-qr");
    for (unsigned lang=LANG_EN; lang<LANG_COUNT; ++lang) {
        static const char *const codes[] = {"ko","en","ja","zh","es"};
        char url[64], name[32];
        snprintf(url,sizeof(url),"https://192.0.2.123/#0123456789abcdef0123456789abcdef.%s",codes[lang]);
        ui.qr_size = pairing_qr_encode(url, qr);
        assert(ui.qr_size == PAIRING_QR_SIDE);
        ui.language = lang;
        ui_render(&ui);
        snprintf(name,sizeof(name),"api-qr-%s",codes[lang]);
        save(name);
    }
    ui.language = LANG_KO;
    ui.qr_size = pairing_qr_encode("https://192.0.2.123/#0123456789abcdef0123456789abcdef", qr);
    ui_render(&ui);
    tap(350, 737);
    assert(ui.page == API_CERT);
    save("api-certificate");
    tap(44, 44);
    assert(ui.page == API_QR);
    assert(tap(120, 737) == STOP_QR && ui.page == API_KEYS && !ui.qr);
    assert(tap(235, 310) == START_QR);
    ui_key_received(&ui, "short", ++now);
    assert(ui.page == API_KEYS && ui.key_error);
    assert(tap(235, 310) == START_QR);
    // An arriving key may not be approved by the release of a previous tap.
    assert(ui_input(&ui, 350, 737, true, ++now) == NONE);
    strcpy(ui.key_input, "preview-only-not-a-real-api-key-7xQ2");
    ui_key_received(&ui, ui.key_input, ++now);
    assert(ui_input(&ui, 350, 737, false, ++now) == NONE);
    assert(ui.page == API_CONFIRM && ui.from_phone && !ui.qr && !ui.cert_hex[0]);
    save("api-confirm");
    assert(tap(350, 737) == NONE && ui.page == API_STORAGE);
    save("api-storage");
    assert(tap(350, 737) == SAVE_KEY);
    ui_key_done(&ui, true);
    wiped(ui.key_input, sizeof(ui.key_input));
    ui.wifi.has_key = ui.wifi.key_saved = ui.key_saved = true;
    strcpy(ui.key_tail, "7xQ2");
    ui_render(&ui);
    save("api-saved");

    tap(225, 420);
    assert(ui.page == API_INPUT);
    tap(33, 440);
    tap(55, 728);
    tap(39, 536);
    tap(96, 536);
    tap(55, 728);
    tap(145, 728);
    tap(125, 344);
    assert(!strcmp(ui.key_input, "q-3_") && ui.key_pos == 3);
    tap(417, 45);
    assert(ui.key_pos == 4);
    for (int i = 0; i < 12; ++i) tap(79, 344);
    assert(ui.key_pos == 16);
    save("api-input");
    tap(370, 728);
    assert(ui.page == API_CONFIRM && !ui.from_phone);
    ui_tick(&ui, now += 120001);
    assert(ui.page == API_KEYS && ui.key_saved);
    wiped(ui.key_input, sizeof(ui.key_input));
    tap(220, 737);
    assert(ui.page == API_DELETE);
    tap(120, 737);
    assert(ui.page == API_KEYS && ui.key_saved);
    tap(44, 44);
    assert(ui.page == SETTINGS);
}

static void test_usb_keyboard(void)
{
    assert(ui.page==SETTINGS && !ui.export_panel);
    unsigned volume=ui.volume;
    ui.export_state=EXPORT_OFFLINE;
    assert(tap(155,737)==NONE && ui.page==SETTINGS && ui.export_panel);
    assert(tap(351,737)==NONE && ui.export_panel);
    assert(tap(340,461)==NONE && !ui.export_full && volume==ui.volume);
    assert(ui_input(&ui,351,737,true,++now)==NONE);
    ui.export_state=EXPORT_READY;
    ui_export_bar(&ui);
    assert(ui_input(&ui,351,737,false,++now)==NONE);
    save("export-test");
    assert(tap(90,287)==NONE && ui.export_hex && ui.page==SETTINGS);
    assert(tap(351,737)==EXPORT_NOTES && ui.page==SETTINGS && !ui.export_full);
    ui.export_state=EXPORT_SENDING;
    ui_export_bar(&ui);
    assert(tap(44,44)==CANCEL_NOTES && ui.export_panel);
    ui.export_state=EXPORT_OFFLINE;
    ui_export_bar(&ui);
    assert(tap(44,44)==NONE && !ui.export_panel && !ui.export_hex && ui.page==SETTINGS);
}

static void test_export(void)
{
    const unsigned volume=ui.volume;
    ui.call=FINISHED;
    ui.export_state=EXPORT_OFFLINE;
    ui_render(&ui);
    save("export-offline");
    assert(tap(110,630)==NONE && ui.volume==volume && !ui.export_panel);
    // The button must stay disarmed if USB3 connects under a finger.
    assert(ui_input(&ui,220,635,true,++now)==NONE);
    ui.export_state=EXPORT_READY;
    ui.top=HEIGHT;
    ui.bottom=0;
    ui_export_bar(&ui);
    assert(ui.top==590 && ui.bottom==680);
    assert(ui_input(&ui,220,635,false,++now)==NONE && !ui.export_panel);
    save("export-ready");
    assert(tap(20,635)==NONE && !ui.export_panel);
    assert(ui_input(&ui,220,635,true,++now)==NONE);
    assert(ui_input(&ui,250,635,false,++now)==NONE && !ui.export_panel); // swipe
    assert(ui_input(&ui,220,635,true,++now)==NONE);
    ui.export_state=EXPORT_OFFLINE;
    assert(ui_input(&ui,220,635,false,++now)==NONE && !ui.export_panel);
    ui.export_state=EXPORT_READY;
    assert(ui_input(&ui,220,635,true,++now)==NONE);
    ui.export_state=EXPORT_WAITING;
    ui_export_bar(&ui);
    ui.export_state=EXPORT_READY;
    ui_export_bar(&ui);
    assert(ui_input(&ui,220,635,false,++now)==NONE && !ui.export_panel); // cable bounced

    // Opening and configuring a panel must never type or touch the underlying page.
    assert(tap(110,630)==NONE && ui.export_panel && ui.page==CHAT && ui.volume==volume);
    assert(!ui.export_hex && !ui.export_full);
    save("export-confirm");
    assert(tap(90,281)==NONE && ui.export_hex);
    assert(tap(331,455)==NONE && ui.export_full);
    save("export-full");
    assert(tap(90,175)==NONE && !ui.export_hex);
    assert(tap(120,455)==NONE && !ui.export_full);
    assert(tap(240,635)==NONE && ui.export_panel);
    assert(ui_input(&ui,222,162,true,++now)==NONE);
    assert(ui_input(&ui,222,350,false,++now)==NONE && ui.offset==0);
    // No starts when crossing the button edge, losing touch, swiping or reconnecting.
    assert(ui_input(&ui,244,734,true,++now)==NONE);
    assert(ui_input(&ui,248,734,false,++now)==NONE);
    assert(ui_input(&ui,351,737,true,++now)==NONE);
    assert(ui_input(&ui,398,737,true,++now)==NONE);
    assert(ui_input(&ui,351,737,false,++now)==NONE);
    assert(ui_input(&ui,351,737,true,++now)==NONE);
    ui.touch_ok=false;
    assert(ui_input(&ui,351,737,false,++now)==NONE);
    ui.touch_ok=true;
    assert(ui_input(&ui,351,737,true,++now)==NONE);
    ui.export_state=EXPORT_OFFLINE;
    ui_export_bar(&ui);
    ui.export_state=EXPORT_READY;
    ui_export_bar(&ui);
    assert(ui_input(&ui,351,737,false,++now)==NONE);
    assert(tap(351,737)==EXPORT_NOTES && ui.export_panel);
    ui.export_state=EXPORT_SENDING;
    ui.export_progress=47;
    ui.top=HEIGHT;
    ui.bottom=0;
    ui_export_bar(&ui);
    assert(ui.top==610 && ui.bottom==774);
    save("export-progress");
    assert(tap(90,281)==NONE && !ui.export_hex);
    assert(tap(331,455)==NONE && !ui.export_full);
    assert(ui_input(&ui,351,737,true,++now)==CANCEL_NOTES);
    // A rapid stop acknowledgement cannot turn the same press into a retry.
    ui.export_state=EXPORT_ERROR;
    ui_export_bar(&ui);
    assert(ui_input(&ui,351,737,false,++now)==NONE && ui.export_panel);
    assert(tap(351,737)==EXPORT_NOTES);
    ui.export_state=EXPORT_SENT;
    ui_export_bar(&ui);
    save("export-complete");
    assert(tap(110,737)==NONE && !ui.export_panel && ui.page==CHAT);

    ui.export_partial=true;
    for(int state=EXPORT_OFFLINE;state<=EXPORT_ERROR;++state) {
        ui.export_state=(export_state_t)state;
        ui_export_bar(&ui);
        bool enabled=state==EXPORT_READY || state==EXPORT_SENT || state==EXPORT_ERROR;
        assert(tap(240,635)==NONE && ui.export_panel==enabled);
        if (enabled) {
            assert(tap(351,737)==EXPORT_NOTES);
            assert(tap(44,44)==NONE && !ui.export_panel && ui.page==CHAT);
        }
    }
    ui.export_partial=false;
    ui.export_state=EXPORT_READY;
    ui.call=INTERRUPTED;
    assert(tap(240,635)==NONE && ui.export_panel && ui.page==CHAT);
    assert(tap(331,455)==NONE && ui.export_full);
    assert(tap(90,281)==NONE && ui.export_hex);
    assert(tap(351,737)==EXPORT_NOTES && ui.export_full && ui.export_hex);
    assert(tap(110,737)==NONE && !ui.export_panel && !ui.export_full && !ui.export_hex);
    // A press while the call is ending must not turn into an export.
    ui.call=ENDING;
    assert(ui_input(&ui,40,635,true,++now)==NONE);
    ui.call=FINISHED;
    assert(ui_input(&ui,40,635,false,++now)==NONE);
    assert(ui.volume==volume && !ui.export_panel);
}

static void test_chat(void)
{
    assert(ui.page == HOME);
    // A connection finishing between finger down and up cannot start a call.
    ui.net = SYNCING;
    assert(ui_input(&ui, 240, 640, true, ++now) == NONE);
    ui.net = READY;
    assert(ui_input(&ui, 240, 640, false, ++now) == NONE);
    assert(ui_input(&ui, 100, 530, true, ++now) == VOLUME_CHANGE && ui.volume == 0);
    assert(ui_input(&ui, 351, 530, true, ++now) == VOLUME_CHANGE && ui.volume == 100);
    assert(ui_input(&ui, 240, 640, false, ++now) == NONE && ui.page == HOME);
    assert(tap(222, 530) == VOLUME_CHANGE && ui.volume == 50);
    assert(tap(120, 737) == NONE && ui.page == PREVIEW);
    for (int i = 0; i < 20; ++i) ui_tick(&ui, now += 250);
    assert(ui.captions.count == 2 && strlen(ui.captions.blocks[1].text) > 100);
    save("preview");
    ui.export_state=EXPORT_READY;
    ui.top=HEIGHT;
    ui.bottom=0;
    ui_export_bar(&ui);
    assert(ui.top==HEIGHT && ui.bottom==0 && tap(40,635)==NONE);
    ui.export_state=EXPORT_OFFLINE;
    assert(tap(120, 737) == NONE && ui.captions.count == 1);
    assert(tap(350, 737) == NONE && ui.page == HOME);
    assert(tap(240, 640) == CALL);
    ui.page = CHAT;
    ui.call = STARTING;
    assert(tap(225, 737) == HANG_UP);
    ui.call = LISTENING;
    ui.duration = 42;
    ui.captions = (live_transcript_t){0};
    ui_render(&ui);
    save("listening");
    ui.captions = (live_transcript_t){
        .count = 4,
        .blocks = {
            {.speaker=LIVE_SPEAKER_USER, .text="작은 화분에 허브를 키워 보고 싶어요."},
            {.speaker=LIVE_SPEAKER_ASSISTANT, .text="햇빛이 잘 드는 창가라면 바질은 어때요? 잘라낸 잎을 파스타에 올려도 좋아요."},
            {.speaker=LIVE_SPEAKER_USER, .text="물은 얼마나 자주 줘야 하나요?"},
            {.speaker=LIVE_SPEAKER_ASSISTANT, .text="겉흙이 마르면 화분 아래로 물이 조금 흘러나올 만큼 주세요. 받침에 남은 물은 비워 주세요."},
        }
    };
    ui_captions(&ui);
    save("chat");
    assert(tap(100, 630) == VOLUME_CHANGE && ui.volume == 0);
    assert(tap(344, 630) == VOLUME_CHANGE && ui.volume == 100);
    assert(tap(198, 630) == VOLUME_CHANGE && ui.volume == 40);
    assert(tap(120, 737) == MUTE_MIC);
    ui.call = MUTED_MIC;
    ui_render(&ui);
    save("muted");
    assert(tap(120, 737) == UNMUTE_MIC);
    ui.call = LISTENING;
    for (unsigned i = 4; i < LIVE_TRANSCRIPT_BLOCKS; ++i)
        ui.captions.blocks[i] = ui.captions.blocks[i % 4];
    ui.captions.count = LIVE_TRANSCRIPT_BLOCKS;
    ui_render(&ui);
    assert(ui.max_offset > 0 && !ui.offset);
    assert(ui_input(&ui, 205, 162, true, ++now) == NONE);
    assert(ui_input(&ui, 205, 350, false, ++now) == NONE && ui.offset > 0);
    assert(tap(240, 556) == NONE && !ui.offset);
    assert(tap(350, 737) == HANG_UP);
    ui.call = ENDING;
    assert(tap(350, 737) == NONE);
    ui.call = LISTENING;
    assert(ui_input(&ui, 120, 737, true, ++now) == NONE);
    ui.call = INTERRUPTED;
    ui.retryable = true;
    ui.notice = "연결 끊김 · 다시 연결하면 새 대화가 시작됩니다";
    ui_render(&ui);
    save("reconnect");
    assert(ui_input(&ui, 120, 737, false, ++now) == NONE);
    ui.net = OFFLINE;
    assert(tap(120, 737) == NONE);
    assert(ui_input(&ui, 120, 737, true, ++now) == NONE);
    ui.net = READY;
    assert(ui_input(&ui, 120, 737, false, ++now) == NONE);
    assert(tap(120, 737) == CALL);
    assert(ui.captions.count == LIVE_TRANSCRIPT_BLOCKS);
    ui.retryable = false;
    ui.notice = NULL;
    test_export();
    ui.call = FINISHED;
    ui_render(&ui);
    assert(tap(350, 737) == NONE && ui.page == HOME);
}

static void test_languages(void)
{
    assert(ui.page == HOME && ui.language == LANG_KO);
    assert(tap(240, 452) == NONE && ui.page == LANGUAGE);
    save("language");
    // Neither a swipe nor crossing a gap between rows should select a language.
    assert(ui_input(&ui, 224, 189, true, ++now) == NONE);
    assert(ui_input(&ui, 224, 299, false, ++now) == NONE && ui.language == LANG_KO);
    assert(ui_input(&ui, 224, 236, true, ++now) == NONE);
    assert(ui_input(&ui, 224, 252, false, ++now) == NONE && ui.language == LANG_KO);
    assert(tap(224, 243) == NONE && ui.language == LANG_KO);
    assert(tap(224, 189) == NONE); // No redundant flash write
    assert(tap(44, 44) == NONE && ui.page == HOME);

    assert(tap(350, 737) == NONE && ui.page == SETTINGS);
    assert(tap(200, 394) == NONE && ui.page == LANGUAGE);
    assert(tap(240, 299) == SET_LANGUAGE && ui.language == LANG_EN);
    ui.language = LANG_KO; // Simulate restoring the previous language on storage failure.
    ui.language_error = true;
    ui_render(&ui);
    assert(tap(240, 299) == SET_LANGUAGE && ui.language == LANG_EN && !ui.language_error);
    assert(tap(240, 737) == NONE && ui.page == SETTINGS);
    ui.export_state = EXPORT_READY;
    assert(tap(155, 737) == NONE && ui.export_panel && ui.export_hex && !ui.export_full);
    assert(tap(90, 175) == NONE && ui.export_hex);
    assert(tap(44, 44) == NONE && !ui.export_panel && ui.page == SETTINGS);
    assert(tap(44, 44) == NONE && ui.page == HOME);

    static const struct {
        unsigned lang;
        const char *name, *question, *ending;
    } samples[] = {
        {LANG_EN, "preview-en", "Why do sunsets look red?", "our eyes."},
        {LANG_JA, "preview-ja", "夕日はなぜ赤く見えるの？", "届くからです。"},
        {LANG_ZH, "preview-zh", "为什么夕阳看起来是红色的？", "更高。"},
        {LANG_ES, "preview-es", "¿Por qué se ve rojo el cielo al atardecer?", "más luz roja."}
    };
    for (unsigned i = 0; i < sizeof(samples) / sizeof(samples[0]); ++i) {
        unsigned lang = samples[i].lang;
        assert(tap(240, 452) == NONE && ui.page == LANGUAGE);
        assert(tap(240, 189 + 110 * lang) == (i ? SET_LANGUAGE : NONE));
        assert(ui.language == lang && ui.page == LANGUAGE);
        assert(tap(240, 737) == NONE && ui.page == HOME);
        char name[32];
        const char *suffix = strrchr(samples[i].name, '-');
        snprintf(name, sizeof(name), "home%s", suffix);
        save(name);
        assert(tap(350, 737) == NONE && ui.page == SETTINGS);
        snprintf(name, sizeof(name), "settings%s", suffix);
        save(name);
        assert(tap(44, 44) == NONE && ui.page == HOME);
        assert(tap(120, 737) == NONE && ui.page == PREVIEW);
        assert(ui.captions.count == 1 && !strcmp(ui.captions.blocks[0].text, samples[i].question));
        for (int j = 0; j < 20; ++j) ui_tick(&ui, now += 250);
        assert(ui.captions.count == 2 && strstr(ui.captions.blocks[1].text, samples[i].ending));
        assert(!ui.max_offset && ui.language == lang);
        save(samples[i].name);
        assert(tap(120, 737) == NONE && ui.captions.count == 1);
        assert(tap(350, 737) == NONE && ui.page == HOME);
    }
    ui.page = CHAT;
    ui.call = FINISHED;
    ui_render(&ui);
    assert(tap(240, 635) == NONE && ui.export_panel && ui.export_hex && ui.export_full);
    assert(tap(90, 175) == NONE && ui.export_hex);
    assert(tap(120, 455) == NONE && !ui.export_full && ui.export_hex);
    assert(tap(351, 737) == EXPORT_NOTES && ui.export_hex);
    assert(tap(44, 44) == NONE && !ui.export_panel);
    assert(tap(350, 737) == NONE && ui.page == HOME);
    assert(tap(240, 452) == NONE && ui.page == LANGUAGE);
    assert(tap(240, 189) == SET_LANGUAGE && ui.language == LANG_KO);
    assert(tap(44, 44) == NONE && ui.page == HOME);
}

// Check the actual baked glyph widths after alignment and size selection.
static struct bounds { int x, end, y, size; } labels[128];
static int label_count, errors, frames;
static bool checking, saw_language;

void check_label(const ui_t *s, int x, int y, int w, int size, const char *text)
{
    if (!checking || !w) return;
    if (!strcmp(text, ui_text(s->language, TXT_CONTROL_LANGUAGE))) saw_language=true;
    if (s->language != LANG_KO && !(s->page == LANGUAGE && !strcmp(text, "한국어"))) {
        for (const unsigned char *p=(const unsigned char *)text; *p; ++p) {
            if (*p >= 0xea && *p <= 0xed && p[1] && p[2]) {
                unsigned code = ((*p & 15) << 12) | ((p[1] & 63) << 6) | (p[2] & 63);
                assert(code < 0xac00 || code > 0xd7a3);
            }
        }
    }
    bool bad = x < 8 || x+w > SIDE-8 || y-size/2 < 0 || y+size/2 >= HEIGHT;
    if (s->page == CHAT && !s->export_panel && y < 80 && x < 324 && x+w > 234)
        bad = true;
    for (int i=0; i<label_count; ++i) {
        struct bounds b = labels[i];
        if (abs(y-b.y) < (size+b.size)/2 && x < b.end && b.x < x+w) bad=true;
    }
    assert(label_count < (int)(sizeof(labels)/sizeof(labels[0])));
    labels[label_count++] = (struct bounds){x,x+w,y,size};
    if (bad) {
        ++errors;
        fprintf(stderr,"Layout lang=%u page=%d x=%d..%d y=%d %s\n",s->language,s->page,x,x+w,y,text);
    }
}

static void check_page(page_t page)
{
    ui.page=page;
    label_count=0;
    saw_language=false;
    ui_render(&ui);
    if (!ui.export_panel && (page==HOME || page==SETTINGS || page==LANGUAGE))
        assert(saw_language);
    ++frames;
}

static void test_translations(void)
{
    checking=true;
    assert(!strcmp(ui_text(LANG_COUNT,TXT_CONTROL_LANGUAGE),"대화 언어"));
    for (unsigned lang=0; lang<LANG_COUNT; ++lang) {
        for (int id=1; id<TXT_COUNT; ++id) assert(*ui_text(lang,id));
        ui=(ui_t){.font=font,.orbs=art,.pixels=pixels,.touch_ok=true,.sdk=PASSED,
                  .language=lang,.net=READY,.volume=100,.qr_seconds=180,.key_saved=true,
                  .key_tail="1234",.ssid="Example",.wifi={.has_key=true,.saved=true,
                  .ssid="Example",.saved_ssid="Example",.count=1,.aps={{.ssid="Example"}}}};
        memset(ui.cert_hex,'A',64);
        for (int p=HOME; p<=LANGUAGE; ++p) check_page(p);
        ui.language_error=true;
        check_page(LANGUAGE);
        for (int net=UNSET; net<=CLOCK_ERROR; ++net) {
            ui.net=net;
            check_page(HOME);
            check_page(WIFI_LIST);
        }
        ui.net=READY;
        ui.wifi.has_key=ui.key_saved=false;
        check_page(HOME);
        check_page(API_KEYS);
        ui.wifi.has_key=ui.key_saved=true;
        ui.sdk=FAILED;
        check_page(HOME);
        ui.sdk=PASSED;
        ui.touch_ok=false;
        check_page(HOME);
        ui.touch_ok=true;
        for (int t=TONE_IDLE; t<=TONE_ERROR; ++t) {
            ui.tone=t;
            check_page(SETTINGS);
        }
        ui.wifi.scanning=true;
        check_page(WIFI_LIST);
        ui.wifi.scanning=false;
        ui.wifi.scan_error=ui.key_error=true;
        ui.wifi.count=0;
        check_page(WIFI_LIST);
        check_page(API_KEYS);
        ui.key_locked=true;
        check_page(API_KEYS);
        ui.symbols=true;
        check_page(WIFI_PASSWORD);
        check_page(API_INPUT);
        for (int state=STARTING; state<=INTERRUPTED; ++state) {
            ui.call=state;
            check_page(CHAT);
        }
        ui.retryable=true;
        for (int id=TXT_CONTROL_IDLE_NOTICE; id<=TXT_CONTROL_CHECK_WIFI_KEY; ++id) {
            ui.notice=ui_text(lang,id);
            check_page(CHAT);
        }
        ui.notice=NULL;
        ui.call=FINISHED;
        ui.export_partial=true;
        ui.export_progress=100;
        for (int state=EXPORT_OFFLINE; state<=EXPORT_ERROR; ++state) {
            ui.export_state=state;
            ui.export_panel=false;
            check_page(CHAT);
            ui.export_panel=true;
            check_page(CHAT);
            check_page(SETTINGS);
        }
    }
    assert(!errors);
    printf("PASS: %d localized layouts in %d languages\n",frames,LANG_COUNT);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    out = argv[1];
    load("firmware/main/font.bin", font, sizeof(font));
    assert(load("main/orb.bin", art, sizeof(art)) == sizeof(art));
    ui = (ui_t){.font=font, .orbs=art, .pixels=pixels, .motion_bg=motion_cache, .touch_ok=true,
                .sdk=PASSED, .volume=35, .top=HEIGHT};
    ui_render(&ui);
    assert(ui.top == 0 && ui.bottom == HEIGHT);
    save("first-run");
    assert(tap(240, 640) == SCAN_WIFI && ui.page == WIFI_LIST);
    tap(44, 44);
    tap(44, 44);
    assert(tap(350, 737) == NONE && ui.page == SETTINGS);
    test_wifi();
    test_keys();
    save("settings");
    test_usb_keyboard();
    assert(tap(250, 574) == PLAY_TONE);
    ui.tone = TONE_SENT;
    ui_render(&ui);
    save("audio-test");
    tap(44, 44);
    assert(ui.page == HOME);
    save("home");
    test_chat();
    test_languages();
    test_translations();
    puts("PASS: P4 controls, Wi-Fi, touch keyboard, pairing QR, confirmation, five caption languages, volume, mute and USB export");
    return 0;
}
