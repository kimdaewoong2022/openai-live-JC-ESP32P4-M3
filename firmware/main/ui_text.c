// SPDX-License-Identifier: Apache-2.0
#include "ui_text.h"

// Flash-resident, constant-time lookup. No heap or per-frame string matching.
static const char *const catalog[TXT_COUNT][LANG_COUNT] = {
    [TXT_EMPTY] = {"", "", "", "", ""},
#define UI_TEXT(key, ko, en, ja, zh, es) \
    [TXT_##key] = {[LANG_KO]=ko, [LANG_EN]=en, [LANG_JA]=ja, [LANG_ZH]=zh, [LANG_ES]=es},
#include "ui_setup.inc"
#include "ui_controls.inc"
#undef UI_TEXT
};

const char *ui_text(unsigned language, ui_text_id_t id)
{
    if ((unsigned)id >= TXT_COUNT) return "";
    if (language >= LANG_COUNT) language = LANG_KO;
    return catalog[id][language];
}
