// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "language.h"

// Catalog order is Korean, English, Japanese, simplified Chinese, Spanish.
// Use an ID for UI copy only. User text, SSIDs and secrets never enter this table.
typedef enum {
    TXT_EMPTY,
#define UI_TEXT(key, ko, en, ja, zh, es) TXT_##key,
#include "ui_setup.inc"
#include "ui_controls.inc"
#undef UI_TEXT
    TXT_COUNT
} ui_text_id_t;

const char *ui_text(unsigned language, ui_text_id_t id);
