// USB3, physical confirmation only. No host commands or Enter.
#include "p4_keyboard.h"
#include "ui_text.h"
#include "hid_text.h"
#include "note_text.h"
#include <stdatomic.h>
#include <string.h>
#include <stdlib.h>
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "class/hid/hid_device.h"

static const uint8_t keyboard_report[] = { TUD_HID_REPORT_DESC_KEYBOARD() };
// 1 ms: one FS frame or eight HS microframes.
#define KEYBOARD_CONFIG(interval) \
    TUD_CONFIG_DESCRIPTOR(1,1,0,TUD_CONFIG_DESC_LEN+TUD_HID_DESC_LEN,0,500), \
    TUD_HID_DESCRIPTOR(0,0,HID_ITF_PROTOCOL_KEYBOARD,sizeof(keyboard_report),0x81,8,interval)
static const uint8_t config_fs[]={ KEYBOARD_CONFIG(1) };
static const uint8_t config_hs[]={ KEYBOARD_CONFIG(4) };
static atomic_bool online,active,stop,success,failed;
static atomic_uint generation,progress;
static struct {
    char *text;
    size_t bytes;
    bool hex;
    uint32_t generation;
} job;

uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance) { return keyboard_report; }

uint16_t tud_hid_get_report_cb(uint8_t instance,uint8_t id,hid_report_type_t type,
                              uint8_t *buffer,uint16_t size)
{
    if (id || type!=HID_REPORT_TYPE_INPUT || size<8) return 0;
    memset(buffer,0,8);
    return 8;
}

void tud_hid_set_report_cb(uint8_t instance,uint8_t id,hid_report_type_t type,
                           const uint8_t *data,uint16_t len)
{
    // Keyboard LEDs cannot arm the sender or cause keystrokes.
}

void tud_hid_report_failed_cb(uint8_t instance,hid_report_type_t type,
                              const uint8_t *report,uint16_t bytes)
{
    atomic_store(&failed,true);
}

static void link_changed(tinyusb_event_t *event,void *arg)
{
    bool attached=event->id==TINYUSB_EVENT_ATTACHED || event->id==TINYUSB_EVENT_RESUMED;
    atomic_store(&online,false);
    atomic_fetch_add(&generation,1);
    atomic_store(&stop,true);
    if (attached) atomic_store(&online,true);
}

bool keyboard_init(void)
{
    tinyusb_config_t config=TINYUSB_DEFAULT_CONFIG(link_changed);
    config.descriptor.full_speed_config=config_fs;
    config.descriptor.high_speed_config=config_hs;
    return tinyusb_driver_install(&config)==ESP_OK;
}

bool keyboard_connected(void) { return atomic_load(&online) && tud_mounted() && !tud_suspended(); }
uint32_t keyboard_epoch(void) { return atomic_load(&generation); }
bool keyboard_busy(void) { return atomic_load(&active); }
bool keyboard_success(void) { return atomic_load(&success); }
unsigned keyboard_progress(void) { return atomic_load(&progress); }
void keyboard_cancel(void) { atomic_store(&stop,true); }

static bool same_host(void)
{
    return job.generation==keyboard_epoch() && keyboard_connected();
}

static bool proceed(void)
{
    return same_host() && !atomic_load(&stop) && !atomic_load(&failed);
}

static bool ready(void)
{
    // Wait for consumption of the previous report. Never replay a key.
    for (int retry=0;retry<100 && same_host();++retry) {
        if (tud_hid_ready()) return true;
        vTaskDelay(1);
    }
    return false;
}

static bool send_key(uint8_t mod,uint8_t key)
{
    uint8_t keys[6]={key,0,0,0,0,0};
    if (!ready() || !proceed() || !tud_hid_keyboard_report(0,mod,keys)) return false;
    vTaskDelay(pdMS_TO_TICKS(2));
    return true;
}

static bool release(void)
{
    // Release Shift or Option on cancellation too.
    if (!ready() || !tud_hid_keyboard_report(0,0,NULL)) return false;
    vTaskDelay(pdMS_TO_TICKS(2));
    return ready() && !atomic_load(&failed);
}

static bool type_text(void)
{
    if (!proceed() || !release()) return false;
    for (size_t pos=0;pos<job.bytes;) {
        uint8_t key[8],mod[8];
        size_t used=0;
        size_t n=hid_text_unit(job.text+pos,job.hex,key,mod,&used);
        if (!n || n>8 || !used || used>job.bytes-pos) return false;
        // Option must remain down for all digits of one Unicode scalar.
        if (job.hex && !send_key(KEYBOARD_MODIFIER_LEFTALT,0)) return false;
        for (size_t i=0;i<n;++i) {
            if (!send_key(mod[i],key[i]) ||
                !send_key(job.hex && i+1<n ? KEYBOARD_MODIFIER_LEFTALT : 0,0))
                return false;
        }
        pos+=used;
        atomic_store(&progress,(unsigned)(pos*100/job.bytes));
    }
    return true;
}

static void forget_job(void)
{
    if (job.text) {
        explicit_bzero(job.text,job.bytes);
        free(job.text);
    }
    job.text=NULL;
    job.bytes=0;
}

static void sender(void *unused)
{
    bool ok=type_text();
    bool released=release();
    atomic_store(&success,ok && released && proceed());
    forget_job();
    atomic_store(&active,false);
    vTaskDelete(NULL);
}

bool keyboard_start(const uint8_t *data,size_t size,bool sample,bool full,bool hex,
                    unsigned language)
{
    if (keyboard_busy() || !keyboard_connected()) return false;
    const char *test=ui_text(language, TXT_CONTROL_USB_SAMPLE);
    size_t capacity=sample ? strlen(test)+1 : full ? size+64 : 4096;
    job.generation=keyboard_epoch();
    job.hex=hex || language!=LANG_KO;
    job.text=heap_caps_malloc(capacity,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if (!job.text) return false;
    bool truncated=false;
    if (sample) {
        job.bytes=strlen(test);
        memcpy(job.text,test,job.bytes+1);
    } else {
        job.bytes=note_text(job.text,capacity,data,size,full,language,&truncated);
    }
    atomic_store(&progress,0);
    atomic_store(&success,false);
    atomic_store(&stop,false);
    atomic_store(&failed,false);
    if (!job.bytes || truncated || !same_host()) {
        forget_job();
        return false;
    }
    atomic_store(&active,true);
    if (xTaskCreatePinnedToCore(sender,"usb_text",4096,NULL,3,NULL,1)!=pdPASS) {
        forget_job();
        atomic_store(&active,false);
        return false;
    }
    return true;
}
