// One session in volatile memory. The Mac has no command to request or type it.
#include "p4_notes.h"
#include "p4_keyboard.h"
#include <stdatomic.h>
#include <string.h>

static struct {
    uint8_t *data;
    size_t capacity, used;
    atomic_bool writing;
    bool sealed, partial, open;
    uint32_t start, seconds;
} archive;

// Managed by the screen task. Keyboard completions are polled, never rendered
// from the USB task. A changed host or resume always requires a fresh tap.
static export_state_t result=EXPORT_READY;
static uint32_t epoch;
static bool test_result;

static void wipe(void *p,size_t n)
{
    volatile uint8_t *bytes=p;
    while (n--) *bytes++=0;
}

void notes_init(uint8_t *memory,size_t capacity)
{
    archive.data=memory;
    archive.capacity=memory && capacity<=NOTES_CAPACITY ? capacity : 0;
    epoch=keyboard_epoch();
}

void notes_discard(void)
{
    atomic_store(&archive.writing,false);
    notes_cancel();
    archive.open=archive.sealed=archive.partial=false;
    wipe(archive.data,archive.used);
    archive.used=archive.seconds=0;
}

void notes_begin(uint32_t now)
{
    notes_discard();
    archive.start=now;
    archive.open=true;
    atomic_store(&archive.writing,true);
}

// Binary, little endian. Keep exact UTF-8 bytes and boundaries of deltas.
static void put32(uint8_t *p,uint32_t v)
{
    for (unsigned i=0;i<4;++i) p[i]=(uint8_t)(v>>(8*i));
}

static size_t append(uint8_t *p,size_t available,live_speaker_t role,
                     const char *text,uint32_t from,uint32_t to)
{
    size_t n=strlen(text);
    if (available<13 || !n || n>available-13) return 0;
    p[0]=role==LIVE_SPEAKER_USER ? 0 : 1;
    put32(p+1,from);
    put32(p+5,to);
    put32(p+9,(uint32_t)n);
    memcpy(p+13,text,n);
    return n+13;
}

void notes_delta(live_speaker_t role,const char *text,uint32_t from,uint32_t to)
{
    if (!atomic_load(&archive.writing) || !text || !*text || archive.partial) return;
    if (!archive.capacity) { archive.partial=true; return; }
    size_t n=append(archive.data+archive.used,archive.capacity-archive.used,role,text,from,to);
    if (!n) archive.partial=true; // keep the prefix, never split a code point
    archive.used+=n;
}

void notes_stop(uint32_t now)
{
    if (atomic_exchange(&archive.writing,false))
        archive.seconds=(now-archive.start)/1000;
}

void notes_finish(uint32_t now)
{
    if (!archive.open) return;
    notes_stop(now);
    archive.open=false;
    archive.sealed=true;
}

bool notes_partial(void) { return archive.sealed && archive.partial; }
bool notes_transferring(void) { return keyboard_busy(); }
unsigned notes_progress(void) { return keyboard_progress(); }

void notes_cancel(void)
{
    keyboard_cancel();
    result=EXPORT_READY;
}

void notes_poll(void)
{
    if (epoch!=keyboard_epoch()) {
        epoch=keyboard_epoch();
        notes_cancel();
    }
    if (result==EXPORT_SENDING && !keyboard_busy())
        result=keyboard_success() ? EXPORT_SENT : EXPORT_ERROR;
}

export_state_t notes_state(bool sample)
{
    if (!keyboard_connected()) return EXPORT_OFFLINE;
    if (!sample && (!archive.sealed || !archive.used)) return EXPORT_EMPTY;
    if (keyboard_busy()) return EXPORT_SENDING;
    return sample==test_result ? result : EXPORT_READY;
}

void notes_export(bool sample,bool full,bool hex,unsigned language)
{
    export_state_t state=notes_state(sample);
    if ((state!=EXPORT_READY && state!=EXPORT_SENT && state!=EXPORT_ERROR) ||
        epoch!=keyboard_epoch() || archive.open) return;
    test_result=sample;
    result=keyboard_start(sample ? NULL : archive.data,sample ? 0 : archive.used,
                          sample,full,hex,language) ? EXPORT_SENDING : EXPORT_ERROR;
}
