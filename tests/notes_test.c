// Exercise the production archive, formatter, HID encoder and sender using
// a simulated USB endpoint. No key events are delivered to the host.
#include "p4_notes.h"
#include "p4_keyboard.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TUD_HID_REPORT_DESC_KEYBOARD() 0
#define TUD_CONFIG_DESCRIPTOR(...) 0
#define TUD_HID_DESCRIPTOR(...) 0
#define HID_REPORT_TYPE_INPUT 1
#define KEYBOARD_MODIFIER_LEFTALT 4
#define TINYUSB_EVENT_ATTACHED 1
#define TINYUSB_EVENT_RESUMED 2
#define TINYUSB_EVENT_DETACHED 3
#define TINYUSB_EVENT_SUSPENDED 4
#define TINYUSB_DEFAULT_CONFIG(cb) ((tinyusb_config_t){.handler=cb})
#define ESP_OK 0
#define heap_caps_malloc(n, caps) malloc(n)
#define explicit_bzero(p,n) memset(p,0,n)
#define pdMS_TO_TICKS(t) (t)
#define vTaskDelete(t) ((void)0)
#define pdPASS 1
typedef int hid_report_type_t;
typedef struct { int id; } tinyusb_event_t;
typedef struct {
    void (*handler)(tinyusb_event_t *,void *);
    struct { const uint8_t *full_speed_config,*high_speed_config; } descriptor;
} tinyusb_config_t;
static tinyusb_config_t driver;
static bool connected, stalled;
static uint8_t codes[4096], modifiers[4096];
static unsigned count, cancel_at, unplug_at;
static void (*run)(void *);
static int tinyusb_driver_install(tinyusb_config_t *cfg) { driver=*cfg; return ESP_OK; }
static int queue_task(void (*entry)(void *)) { run=entry; return pdPASS; }
#define xTaskCreatePinnedToCore(entry,...) queue_task(entry)
static bool tud_mounted(void) { return connected; }
static bool tud_suspended(void) { return false; }
static bool tud_hid_ready(void) { return !stalled; }
static void attach(bool yes)
{
    connected=yes;
    tinyusb_event_t event={yes?TINYUSB_EVENT_ATTACHED:TINYUSB_EVENT_DETACHED};
    driver.handler(&event,NULL);
}
static void vTaskDelay(int ticks)
{
    assert(ticks>=1);
    if (cancel_at && count==cancel_at) notes_cancel();
    if (unplug_at && count==unplug_at) attach(false);
}
static bool tud_hid_keyboard_report(int id, int mod, const uint8_t *keys)
{
    assert(!id && count<sizeof(codes));
    assert(mod==0 || mod==2 || mod==4);
    unsigned key=keys ? keys[0] : 0;
    assert(!key || (key>=4 && key<=39) || (key>=44 && key<=56));
    codes[count]=key;
    modifiers[count++]=mod;
    return true;
}

#include "p4_keyboard.c"

static void finish(void)
{
    assert(run && notes_transferring());
    run(NULL);
    run=NULL;
    notes_poll();
    assert(!notes_transferring() && !job.text);
}
static void reset_frames(void)
{
    cancel_at=unplug_at=count=0;
}

int main(void)
{
    uint8_t memory[8192]={0};
    assert(keyboard_init());
    notes_init(memory,sizeof(memory));
    assert(notes_state(true)==EXPORT_OFFLINE);
    notes_begin(0);
    notes_delta(LIVE_SPEAKER_USER,"무엇을 ",0,100);
    notes_delta(LIVE_SPEAKER_USER,"챙길까요?",100,400);
    notes_delta(LIVE_SPEAKER_ASSISTANT,"물을 가져가세요.\n",900,1200);
    notes_stop(1300);
    notes_delta(LIVE_SPEAKER_USER,"늦은 자막",1400,1700);
    notes_finish(1800);
    notes_export(false,false,false,LANG_KO);
    assert(!run && !count);
    attach(true);
    notes_poll();
    assert(!run && !count && notes_state(false)==EXPORT_READY);
    notes_export(false,true,false,LANG_KO);
    assert(job.text && !strcmp(job.text,"나: 무엇을 챙길까요? / 답: 물을 가져가세요."));
    finish();
    assert(count>12 && !codes[count-1] && !modifiers[count-1]);
    assert(notes_progress()==100 && notes_state(false)==EXPORT_SENT);

    reset_frames();
    notes_export(false,false,true,LANG_KO);
    assert(strstr(job.text,"챙길까요?"));
    finish();
    for (unsigned i=1;i+9<count;i+=9) {
        assert(!codes[i] && modifiers[i]==4);
        for (unsigned j=1;j<=8;j++) {
            assert(modifiers[i+j]==(j==8 ? 0 : 4));
            assert((codes[i+j]!=0)==(j%2==1));
        }
    }
    reset_frames();
    cancel_at=3;
    notes_export(false,false,true,LANG_KO);
    finish();
    assert(count==4 && !codes[3] && !modifiers[3] && notes_state(false)==EXPORT_READY);

    reset_frames();
    unplug_at=5;
    notes_export(false,true,false,LANG_KO);
    finish();
    assert(count==5 && notes_state(false)==EXPORT_OFFLINE);
    attach(true);
    notes_poll();
    assert(!run && count==5);
    reset_frames();
    notes_export(false,true,false,LANG_KO);
    attach(false);
    attach(true);
    finish();
    assert(!count);
    notes_export(false,true,true,LANG_KO);
    tinyusb_event_t suspend={TINYUSB_EVENT_SUSPENDED},resume={TINYUSB_EVENT_RESUMED};
    driver.handler(&suspend,NULL);
    assert(notes_state(false)==EXPORT_OFFLINE);
    driver.handler(&resume,NULL);
    finish();
    assert(!count && notes_state(false)==EXPORT_READY);
    stalled=true;
    notes_export(false,false,false,LANG_KO);
    finish();
    assert(!count && notes_state(false)==EXPORT_ERROR);
    stalled=false;
    notes_discard();
    for (size_t i=0;i<sizeof(memory);++i) assert(!memory[i]);
    assert(notes_state(false)==EXPORT_EMPTY);
    notes_export(true,false,false,LANG_KO);
    assert(!strcmp(job.text,"한글 입력 123"));
    finish();
    assert(count>10 && notes_state(true)==EXPORT_SENT);
    for (unsigned lang=LANG_EN; lang<LANG_COUNT; ++lang) {
        reset_frames();
        notes_export(true,false,false,lang);
        assert(job.hex && !strcmp(job.text,ui_text(lang,TXT_CONTROL_USB_SAMPLE)));
        finish();
        assert(count>10 && notes_state(true)==EXPORT_SENT);
    }
    reset_frames();
    notes_begin(100);
    notes_delta(LIVE_SPEAKER_USER,"Decidí viajar.",100,200);
    notes_delta(LIVE_SPEAKER_ASSISTANT,"¡Bien!",300,400);
    notes_finish(500);
    notes_export(false,false,false,LANG_ES);
    assert(job.hex && !strcmp(job.text,"IA: ¡Bien! / Decisión: Decidí viajar."));
    finish();
    assert(count>10 && notes_state(false)==EXPORT_SENT);
    notes_discard();
    notes_init(memory,20);
    notes_begin(100);
    notes_delta(LIVE_SPEAKER_USER,"한글",0,0);
    notes_delta(LIVE_SPEAKER_ASSISTANT,"초과",0,0);
    notes_finish(1300);
    assert(notes_partial());
    notes_export(false,true,false,LANG_KO);
    assert(!strcmp(job.text,"나: 한글"));
    finish();
    puts("PASS archive → summary/full → HID, cutoff, no automatic input, test, cancel, unplug, reconnect and timeouts");
}
