// Exercise the actual P4 renderer on the host. The two optional frame streams
// contain RGB565 pixels only. All transcript text and level curves are fixtures.
#include "ui.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t art[3 * 340 * 246], pixels[SIDE * HEIGHT], before[SIDE * HEIGHT];
static uint16_t background[UI_MOTION_PIXELS];
static uint8_t font[6 * 1024 * 1024];
static ui_t ui;

static size_t load(const char *name, void *dest, size_t capacity)
{
    FILE *fp = fopen(name, "rb");
    assert(fp);
    size_t n = fread(dest, 1, capacity, fp);
    assert(n);
    assert(fgetc(fp) == EOF && !ferror(fp));
    assert(fclose(fp) == 0);
    return n;
}

static void init(page_t page, call_t call, unsigned theme)
{
    ui = (ui_t){.font=font, .orbs=art, .pixels=pixels, .motion_bg=background,
                .sdk=PASSED, .net=READY, .touch_ok=true, .wifi.has_key=true,
                .volume=35, .page=page, .call=call, .theme=theme};
    ui_render(&ui);
}

// The host retains the last frame like the panel. Detect stale pixels and
// writes outside the declared dirty rows, even for skipped and inactive frames.
static bool step(uint32_t ms, unsigned mic, unsigned speaker)
{
    memcpy(before, pixels, sizeof(pixels));
    ui.top = HEIGHT;
    ui.bottom = 0;
    bool drawn = ui_animate(&ui, ms, mic, speaker);
    if (!drawn) {
        assert(!memcmp(before, pixels, sizeof(pixels)));
        return false;
    }
    assert(0 <= ui.top && ui.top < ui.bottom && ui.bottom <= HEIGHT);
    size_t lo = (size_t)ui.top * SIDE, hi = (size_t)ui.bottom * SIDE;
    assert(!memcmp(before, pixels, lo * sizeof(*pixels)));
    assert(!memcmp(before + hi, pixels + hi, sizeof(pixels) - hi * sizeof(*pixels)));
    for(int y=ui.top;y<ui.bottom;y++) {
        for(int i=0;i<15;i++) {
            if (ui.motion_dirty[y] & (1u<<i)) continue;
            int offset=y*SIDE+i*32;
            assert(!memcmp(before+offset,pixels+offset,64));
        }
    }
    assert(ui.bottom <= 390);  // Preserve all labels, sliders and call controls below.
    if (ui.page == CHAT && ui.captions.count)
        assert(ui.bottom <= 85);  // Don't repaint transcript lines for level updates.
    return memcmp(before + lo, pixels + lo, (hi - lo) * sizeof(*pixels)) != 0;
}

static void put_frame(void)
{
    assert(fwrite(pixels, 1, sizeof(pixels), stdout) == sizeof(pixels));
}

static void home_preview(void)
{
    init(HOME, CLOSED, 0);
    unsigned changed = 0;
    for (unsigned i = 0; i < 120; ++i) {
        changed += step(70 * i, 0, 0);
        put_frame();
    }
    assert(changed >= 60);
}

// Smoothly modulated energy values, never audio or microphone samples.
static unsigned envelope(double t, double length)
{
    if (t <= 0 || t >= length) return 0;
    double syllable = .54 + .29 * sin(t * 16) + .15 * sin(t * 23);
    double gate = fmin(1, fmin(t, length - t) * 5.0);
    return (unsigned)(255 * syllable * gate);
}

static void captions(unsigned i)
{
    static const char *const words[] = {
        "해가 질 때는 ", "햇빛이 ", "대기를 더 길게 ", "통과해요. ",
        "파란빛은 ", "먼저 흩어져서 ", "붉은빛이 ", "더 많이 ", "우리 눈에 ", "도달해요."
    };
    if (i == 50) {
        ui.captions = (live_transcript_t){.count=1,
            .blocks={{.speaker=LIVE_SPEAKER_USER, .text="노을은 왜 붉게 보이나요?"},
                     {.speaker=LIVE_SPEAKER_ASSISTANT}}};
        ui_captions(&ui);
    } else if (i >= 60 && i % 5 == 0 && (i-60)/5 < sizeof(words)/sizeof(*words)) {
        char *s = ui.captions.blocks[1].text;
        size_t used = strlen(s);
        const char *word = words[(i-60)/5];
        assert(used + strlen(word) < LIVE_TRANSCRIPT_BYTES);
        memcpy(s + used, word, strlen(word) + 1);
        ui.captions.count = 2;
        ui_captions(&ui);
    }
}

static void chat_preview(void)
{
    init(CHAT, LISTENING, 0);
    unsigned moving = 0, meter = 0;
    for (unsigned i = 0; i < 120; ++i) {
        if (i && i % 10 == 0) {
            ui.duration = i / 10;
            ui_chat_time(&ui);
        }
        captions(i);
        unsigned mic = envelope(i * .1 - 1.3, 3.6);
        unsigned speaker = envelope(i * .1 - 5.8, 5.2);
        bool changed = step(i * 100, mic, speaker);
        if (ui.captions.count) meter += changed;
        else moving += changed;
        put_frame();
    }
    assert(moving >= 20 && meter >= 20);
}

static void tap(int x, int y, uint32_t now)
{
    assert(ui_input(&ui,x,y,true,now) == NONE);
    assert(!step(now+20,0,0));
    assert(ui_input(&ui,x,y,false,now+40) == NONE);
}

static void test_motion(void)
{
    for (unsigned theme = 0; theme < 3; ++theme) {
        init(HOME, CLOSED, theme);
        unsigned moving = 0;
        for (unsigned i = 0; i < 90; ++i)
            moving += step(UINT32_MAX - 2500u + i * 70u, 0, 0);
        assert(moving > 40);
        // Same point in two successive cycles should yield the same pixels,
        // even with hundreds of intervening trails over the cached artwork.
        step(700, 0, 0);
        static uint16_t first[SIDE*HEIGHT];
        memcpy(first, pixels, sizeof(first));
        for (unsigned i=1; i<=120; ++i) step(700 + 70*i, 0, 0);
        assert(!memcmp(first, pixels, sizeof(first)));
        tap(350,737,9150);
        assert(ui.page==SETTINGS);
        tap(398,677,9220);
        assert(ui.motion_off);
        tap(45,45,9300);
        assert(ui.page==HOME);
        assert(!step(9400, 255, 255));
        tap(350,737,9480);
        tap(398,677,9560);
        tap(45,45,9640);
        assert(ui.page==HOME && !ui.motion_off && step(9720,0,0));
        ui.motion_bg=NULL;
        ui_render(&ui);
        assert(!step(9800, 255, 255));
        init(CHAT, LISTENING, theme);
        for (unsigned i = 0; i < 60; ++i)
            step(UINT32_MAX - 3000u + i*100u, i%2 ? 255 : 0, i%3 ? 0 : 255);
    }
    init(CHAT,LISTENING,0);
    step(0,0,0);
    assert(step(100,255,0));
    assert(ui.mic_level && !ui.speaker_level);
    unsigned level = ui.mic_level;
    step(200,0,0);
    assert(ui.mic_level < level && ui.mic_level > 0);
    ui.call=MUTED_MIC;
    ui_render(&ui);
    assert(step(300,255,255));
    assert(!ui.mic_level && ui.speaker_level);
    for (int page = SETTINGS; page <= API_STORAGE; ++page) {
        if (page == CHAT || page == PREVIEW) continue;
        init(page, CLOSED, 0);
        assert(!step(1000,255,255) && !step(1100,0,0));
    }
    for (int call = ENDING; call <= INTERRUPTED; ++call) {
        init(CHAT, call, 0);
        assert(!step(1200,255,255));
    }
    // Animating a call must not interfere with touch actions.
    init(CHAT, LISTENING, 1);
    step(1460, 192, 0);
    assert(ui_input(&ui, 120, 737, true, 1500) == NONE);
    step(1540, 255, 0);
    assert(ui_input(&ui, 120, 737, false, 1580) == MUTE_MIC);
    ui.call = MUTED_MIC;
    ui_render(&ui);
    step(1680, 0, 245);
    assert(ui_input(&ui, 350, 737, true, 1700) == NONE);
    step(1780, 0, 120);
    assert(ui_input(&ui, 350, 737, false, 1800) == HANG_UP);
    puts("PASS  P4 animation bounds, themes, clock rollover, setup pages and touch actions");
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    load("firmware/main/font.bin",font,sizeof(font));
    assert(load("main/orb.bin",art,sizeof(art)) == sizeof(art));
    if (!strcmp(argv[1],"home")) home_preview();
    else if (!strcmp(argv[1],"chat")) chat_preview();
    else if (!strcmp(argv[1],"test")) test_motion();
    else return 1;
    return ferror(stdout) ? 1 : 0;
}
