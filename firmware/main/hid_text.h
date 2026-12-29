#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Consume one scalar from a NUL-terminated UTF-8 string. Returns the count
// of strokes written (1..8) and records bytes consumed in *used. Both counts
// are zero at EOF. Every stroke requires its own key-down and key-up report.
// hex=false: Korean 2-Set. Release all keys after each stroke.
// hex=true: macOS Unicode Hex Input. Keep Option held between strokes of
// this unit, releasing each number/letter key in turn, then release all.
size_t hid_text_unit(const char *utf8, bool hex, uint8_t keys[8],
                     uint8_t mods[8], size_t *used);
