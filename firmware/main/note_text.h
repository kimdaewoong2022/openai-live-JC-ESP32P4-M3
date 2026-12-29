#pragma once
#include "language.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Convert a sealed p4_notes archive to one line of UTF-8 text. Capacity
// includes the terminating NUL. The result is the byte count without it.
// A short output buffer or malformed record sets *truncated if supplied.
// No allocation, no I/O, no persistent copies. Keep the archive stable and
// separate from dst during the call. Language selects labels and summary
// phrases. The underlying conversation stays in its original language.
size_t note_text(char *dst, size_t capacity, const uint8_t *data, size_t size,
                 bool full, unsigned language, bool *truncated);
