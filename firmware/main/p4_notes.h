#pragma once
#include <stddef.h>
#include "ui.h"

// The Live control task calls notes_delta. All other calls are serialized by
// p4_ui. finish/discard may touch the archive only after the SDK is idle.
enum { NOTES_CAPACITY = 2 * 1024 * 1024 };
void notes_init(uint8_t *memory, size_t capacity);
void notes_begin(uint32_t now);
void notes_delta(live_speaker_t speaker, const char *delta, uint32_t from, uint32_t to);
void notes_stop(uint32_t now);
void notes_finish(uint32_t now);
void notes_discard(void);
void notes_poll(void);
export_state_t notes_state(bool sample);
bool notes_partial(void);
bool notes_transferring(void);
unsigned notes_progress(void);
void notes_cancel(void);
// Only the physical confirmation gesture calls this function.
void notes_export(bool sample, bool full, bool hex, unsigned language);
