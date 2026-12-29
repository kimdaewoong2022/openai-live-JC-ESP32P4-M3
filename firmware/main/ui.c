#include "ui.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

typedef uint16_t color_t;
#define RGB(x) (color_t)((((x) >> 19) << 11) | ((((x) >> 10) & 63) << 5) | (((x) >> 3) & 31))
#define BG RGB(0x080c18)
#define INK RGB(0xf5f8ff)
#define MUTED RGB(0xa2aec5)
#define TILE RGB(0x1a2436)
#define EDGE RGB(0x28364d)
#define MINT RGB(0x64f2d9)
#define ERROR RGB(0xff947a)
static const color_t accents[] = {MINT, RGB(0xffb4c8), RGB(0xbff48c)};

typedef struct {
    unsigned code;
    uint8_t size, w, h;
    int8_t left, top, width;
    uint32_t offset;
} glyph_t;
static const glyph_t glyphs[] = {
#include "font.inc"
};

static inline int min(int a, int b)
{
    return a < b ? a : b;
}
static inline int max(int a, int b)
{
    return a > b ? a : b;
}
static void damage(ui_t *s, int a, int b)
{
    s->top = min(s->top, max(a, 0));
    s->bottom = max(s->bottom, min(b, HEIGHT));
}
static inline void point(ui_t *s, int x, int y, color_t c)
{
    if ((unsigned)x < SIDE && (unsigned)y < HEIGHT)
        s->pixels[y * SIDE + x] = c;
}

static void box(ui_t *s, int x, int y, int w, int h, int r, color_t c)
{
    for (int i = 0; i < h; ++i) {
        int k = 0, dy = r - min(i, h - 1 - i);
        while (dy > 0 && (r - k) * (r - k) + dy * dy > r * r + r)
            ++k;
        for (int j = k; j < w - k; ++j)
            point(s, x + j, y + i, c);
    }
}

static void dot(ui_t *s, int x, int y, int r, color_t c)
{
    box(s, x - r, y - r, r * 2 + 1, r * 2 + 1, r, c);
}
static void line(ui_t *s, int x, int y, int endx, int endy, int r, color_t c)
{
    int dx = endx - x, dy = endy - y, n = max(abs(dx), abs(dy));
    dot(s, x, y, r, c);
    for (int k = 1; k <= n; ++k)
        dot(s, x + dx * k / n, y + dy * k / n, r, c);
}

static const glyph_t *next_glyph(const char **cursor, int size)
{
    const unsigned char *p = (const unsigned char *)*cursor;
    unsigned cp = *p++;
    if (cp >= 0xc0) {
        cp &= cp >= 0xf0 ? 7 : cp >= 0xe0 ? 15 : 31;
        while ((*p & 0xc0) == 0x80)
            cp = (cp << 6) | (*p++ & 0x3f);
    }
    *cursor = (const char *)p;
    int l = 0, h = sizeof(glyphs) / sizeof(glyphs[0]);
    while (l < h) {
        int m = l + (h - l) / 2;
        const glyph_t *g = &glyphs[m];
        if (g->size == size && g->code == cp)
            return g;
        if (g->size < size || (g->size == size && g->code < cp))
            l = m + 1;
        else
            h = m;
    }
    if (cp == 0x25a1)
        return NULL;
    const char *missing = "□";
    return next_glyph(&missing, size);
}

static color_t blend(color_t bg, color_t fg, int a)
{
    unsigned r = ((bg >> 11) * (15 - a) + (fg >> 11) * a + 7) / 15;
    unsigned g = (((bg >> 5) & 63) * (15 - a) + ((fg >> 5) & 63) * a + 7) / 15;
    unsigned b = ((bg & 31) * (15 - a) + (fg & 31) * a + 7) / 15;
    return (r << 11) | (g << 5) | b;
}

// Align -1/0/1 = left/centre/right. The y coordinate is the optical centre.
static void label(ui_t *s, int x, int y, int align, int size, color_t c, const char *text)
{
    int w = 0;
    for (const char *p = text; *p;) {
        const glyph_t *g = next_glyph(&p, size);
        if (g)
            w += g->width;
    }
    if (align >= 0)
        x -= align ? w : w / 2;
    int base = y + size * 36 / 100;
    while (*text) {
        const glyph_t *g = next_glyph(&text, size);
        if (!g)
            continue;
        const uint8_t *mask = s->font + g->offset;
        int n = 0;
        for (int j = 0; j < g->h; ++j) {
            int py = base + g->top + j;
            for (int i = 0; i < g->w; ++i, ++n) {
                int px = x + g->left + i;
                // Compact caption glyphs use 2-bit coverage, UI faces use 4.
                int a = size == 24 ? ((mask[n >> 2] >> (6 - 2 * (n & 3))) & 3) * 5
                                   : (mask[n >> 1] >> ((n & 1) ? 0 : 4)) & 15;
                if (!a || (unsigned)px >= SIDE || (unsigned)py >= HEIGHT)
                    continue;
                color_t *d = &s->pixels[py * SIDE + px];
                *d = blend(*d, c, a);
            }
        }
        x += g->width;
    }
}
static void arrow(ui_t *s, int x, int y, color_t c)
{
    line(s, x + 4, y - 10, x - 6, y, 1, c);
    line(s, x - 6, y, x + 4, y + 10, 1, c);
}
static void header(ui_t *s, const char *title)
{
    dot(s, 46, 45, 25, TILE);
    arrow(s, 46, 45, INK);
    label(s, 88, 44, -1, 27, INK, title);
}
static void button(ui_t *s, int x, int w, const char *title, bool primary, int icon)
{
    color_t bg = primary ? accents[s->theme] : TILE;
    color_t fg = primary ? BG : INK;
    box(s, x, 700, w, 74, 22, bg);
    int ox = x + w / 2 - 58, oy = 737;
    if (icon == 1) {
        dot(s, ox, oy, 10, fg);
        dot(s, ox, oy, 8, bg);
        for (int n = -1; n <= 1; n += 2) {
            line(s, ox + n * 8, oy, ox + n * 14, oy, 1, fg);
            line(s, ox, oy + n * 8, ox, oy + n * 14, 1, fg);
        }
        dot(s, ox, oy, 2, fg);
    } else if (icon == 2) {
        ox += 8;
        dot(s, ox, oy, 12, fg);
        dot(s, ox, oy, 10, bg);
        box(s, ox - 1, oy, 3, 7, 1, fg);
        dot(s, ox, oy - 5, 1, fg);
    }
    label(s, x + w / 2 + (icon ? 18 : 0), oy - 1, 0, 22, fg, title);
}

static const char *const net_label[] = {
    "설정 필요", "연결 중", "시간 동기화", "연결됨", "연결 오류", "시간 오류"
};

static void signal_bars(ui_t *s, int x, int y, int rssi)
{
    int strength = 1 + (rssi >= -80) + (rssi >= -70) + (rssi >= -58);
    for (int i = 0; i < 4; ++i)
        box(s, x + i * 7, y + 5 - i * 5, 4, 6 + i * 5, 2,
            i < strength ? accents[s->theme] : EDGE);
}

static void chevron(ui_t *s, int x, int y)
{
    line(s, x - 3, y - 7, x + 4, y, 1, MUTED);
    line(s, x - 3, y + 7, x + 4, y, 1, MUTED);
}

// Only the 24 px face contains the entire Hangul set. Keep UTF-8 intact when
// shortening names in the list and show the whole name on confirmation pages.
static void ssid_label(ui_t *s, int x, int y, int width, const char *ssid, bool wrap)
{
    const char *end = ssid, *cut = ssid;
    int w = 0;
    while (*end) {
        const char *next = end;
        const glyph_t *g = next_glyph(&next, 24);
        if (g)
            w += g->width;
        if (w > width)
            break;
        end = next;
        if (w <= width - 24)
            cut = end;
    }
    if (!*end) {
        label(s, x, y, -1, 24, INK, ssid);
        return;
    }
    char first[36];
    snprintf(first, sizeof(first), "%.*s%s", (int)((wrap ? end : cut) - ssid), ssid,
             wrap ? "" : "…");
    label(s, x, y - (wrap ? 14 : 0), -1, 24, INK, first);
    if (wrap)
        label(s, x, y + 14, -1, 24, INK, end);
}

static bool available(const ui_t *s)
{
    return s->net == READY && s->wifi.has_key && s->sdk == PASSED && s->touch_ok;
}

static const char *key_status(const ui_t *s)
{
    if (s->wifi.key_busy)
        return "처리 중";
    if (s->key_locked)
        return "저장 잠김";
    if (s->wifi.key_unreadable && !s->wifi.has_key)
        return "키 복원 실패";
    if (s->key_error)
        return "등록 확인 필요";
    if (s->key_saved)
        return "암호화 저장됨";
    return s->wifi.has_key ? "임시 사용 중" : "미등록";
}

static void lock_icon(ui_t *s, int x, int y, color_t fg, color_t bg)
{
    box(s, x - 9, y - 14, 18, 19, 9, fg);
    box(s, x - 6, y - 11, 12, 15, 6, bg);
    box(s, x - 12, y - 4, 24, 18, 4, fg);
    dot(s, x, y + 3, 2, bg);
    box(s, x - 1, y + 4, 3, 5, 1, bg);
}

enum { AP_ROWS = 7, AP_TOP = 190, AP_HEIGHT = 70 };

static void wifi_button(ui_t *s, int x, int y, int width, const char *text, color_t fg)
{
    box(s, x, y - 25, width, 50, 16, TILE);
    label(s, x + width / 2, y - 1, 0, 20, fg, text);
}

static void wifi_list(ui_t *s)
{
    const guition_wifi_t *w = &s->wifi;
    color_t accent = accents[s->theme];
    header(s, "Wi-Fi 설정");
    wifi_button(s, 314, 45, 142, w->scanning ? "검색 중" : "다시 검색", w->scanning ? MUTED : accent);

    if (*w->ssid) {
        ssid_label(s, 28, 98, *w->saved_ssid ? 300 : 420, w->ssid, false);
        const char *status = w->save_error ? "저장 오류  ·  다시 시도해 주세요"
                             : s->net == READY && w->saved ? "연결됨  ·  자동 연결 켜짐"
                             : s->net == SYNCING ? "Wi-Fi 연결됨  ·  시간 동기화 중"
                             : s->net == CLOCK_ERROR ? "Wi-Fi 연결됨  ·  시간 동기화 실패"
                             : s->net == OFFLINE ? "연결 실패  ·  눌러서 다시 시도"
                                                : net_label[s->net];
        label(s, 28, 136, -1, 17,
              w->save_error || s->net == OFFLINE || s->net == CLOCK_ERROR ? ERROR : accent, status);
    } else {
        label(s, 28, 100, -1, 22, INK, "연결할 Wi-Fi를 선택하세요");
        label(s, 28, 136, -1, 17, w->save_error ? ERROR : MUTED,
              w->save_error ? "저장 오류  ·  다시 시도해 주세요" : "2.4 GHz  ·  WPA2 / WPA3");
    }
    if (*w->saved_ssid)
        wifi_button(s, 338, 119, 118, "저장 삭제", INK);

    if (w->scanning || s->wifi_request_error || w->scan_error || !w->count) {
        bool error = s->wifi_request_error || w->scan_error;
        const char *message = s->wifi_request_error ? "요청을 처리할 수 없어요"
                              : w->scanning         ? "주변 Wi-Fi를 찾고 있어요"
                              : w->scan_error       ? "검색하지 못했어요"
                                                    : "연결할 Wi-Fi가 없어요";
        box(s, 24, AP_TOP, 432, AP_ROWS * AP_HEIGHT, 18, RGB(0x111b2b));
        label(s, 240, 385, 0, 22, error ? ERROR : INK, message);
        label(s, 240, 430, 0, 17, MUTED,
              error ? "잠시 후 다시 검색해 주세요" : "2.4 GHz WPA2 / WPA3 네트워크만 표시됩니다");
        return;
    }
    unsigned pages = (w->count + AP_ROWS - 1) / AP_ROWS;
    if (s->wifi_page >= pages)
        s->wifi_page = 0;
    int first = s->wifi_page * AP_ROWS;
    int rows = min(AP_ROWS, w->count - first);
    box(s, 24, AP_TOP, 432, rows * AP_HEIGHT, 18, RGB(0x111b2b));
    for (int i = 0; i < rows; ++i) {
        const guition_ap_t *ap = &w->aps[first + i];
        int y = AP_TOP + AP_HEIGHT * i + AP_HEIGHT / 2;
        if (i)
            box(s, 42, y - AP_HEIGHT / 2, 396, 1, 0, EDGE);
        signal_bars(s, 42, y, ap->rssi);
        bool saved = strcmp(ap->ssid, w->saved_ssid) == 0;
        ssid_label(s, 84, y - 1, saved ? 268 : 326, ap->ssid, false);
        if (saved)
            label(s, 411, y, 1, 17, accent, "저장됨");
        chevron(s, 432, y);
    }
    char page[40];
    if (pages > 1) {
        wifi_button(s, 24, 737, 118, "이전", s->wifi_page ? INK : MUTED);
        wifi_button(s, 338, 737, 118, "다음", s->wifi_page + 1 < pages ? INK : MUTED);
        snprintf(page, sizeof(page), "%u / %u", s->wifi_page + 1, pages);
        label(s, 240, 737, 0, 20, MUTED, page);
    } else {
        label(s, 240, 737, 0, 17, MUTED, "연결되면 다음부터 자동으로 연결됩니다");
    }
}

static void wifi_forget(ui_t *s)
{
    header(s, "Wi-Fi 저장 삭제");
    ssid_label(s, 28, 288, 424, s->ssid, true);
    label(s, 28, 366, -1, 22, INK, "저장된 Wi-Fi 정보를 삭제할까요?");
    label(s, 28, 416, -1, 20, MUTED, "현재 연결을 끊고 자동 연결을 해제합니다.");
    label(s, 28, 454, -1, 20, MUTED, "다시 연결하려면 비밀번호가 필요합니다.");
    button(s, 24, 210, "취소", false, 0);
    button(s, 246, 210, "삭제", true, 0);
}

static bool phone_available(const ui_t *s)
{
    return !s->key_locked && !s->wifi.key_busy &&
           (s->net == SYNCING || s->net == READY || s->net == CLOCK_ERROR);
}

static void key_method(ui_t *s, int y, const char *title, const char *hint, bool available, bool phone)
{
    color_t accent = available ? accents[s->theme] : MUTED;
    box(s, 24, y, 432, 84, 18, TILE);
    if (phone) {
        box(s, 49, y + 22, 25, 40, 6, accent);
        box(s, 52, y + 25, 19, 33, 3, TILE);
        box(s, 57, y + 52, 9, 3, 1, accent);
    } else {
        box(s, 42, y + 27, 39, 30, 6, accent);
        box(s, 45, y + 30, 33, 24, 3, TILE);
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 2; ++j)
                box(s, 49 + 7 * i, y + 33 + 6 * j, 4, 4, 1, accent);
        box(s, 53, y + 47, 17, 3, 1, accent);
    }
    label(s, 100, y + 25, -1, 22, available ? INK : MUTED, title);
    label(s, 100, y + 56, -1, 17, MUTED, hint);
    if (available)
        chevron(s, 431, y + 42);
}

static void api_keys(ui_t *s)
{
    header(s, "OpenAI API 키");
    color_t accent = accents[s->theme];
    color_t status_color = s->key_locked || s->key_error ? ERROR : s->key_saved ? accent : MUTED;
    box(s, 24, 86, 432, 96, 18, RGB(0x111b2b));
    lock_icon(s, 56, 115, status_color, RGB(0x111b2b));
    label(s, 84, 114, -1, 22, status_color, key_status(s));
    if (s->wifi.has_key && *s->key_tail) {
        for (int i = 0; i < 5; ++i)
            dot(s, 307 + 10 * i, 115, 3, MUTED);
        label(s, 435, 114, 1, 20, INK, s->key_tail);
    }
    const char *hint = s->wifi.key_busy ? "잠시만 기다려 주세요"
                       : s->key_locked ? "기기에 암호화 키를 먼저 설정하세요"
                       : s->wifi.key_unreadable && !s->wifi.has_key ? "저장된 키를 삭제하고 다시 등록하세요"
                       : s->key_error ? "등록 시간을 넘겼거나 작업이 실패했어요"
                       : s->key_saved ? "다시 켜면 저장된 키를 자동으로 불러옵니다"
                       : s->wifi.has_key ? "현재 키는 전원을 끄면 지워집니다"
                                         : "키를 등록하면 이 기기에 암호화해 저장합니다";
    label(s, 43, 152, -1, 17, MUTED, hint);
    label(s, 28, 232, -1, 20, MUTED, "등록 방법");
    key_method(s, 270, s->key_saved ? "휴대폰으로 키 변경" : "휴대폰으로 등록",
               phone_available(s) ? "QR 코드를 스캔하고 키를 붙여넣으세요"
               : s->wifi.key_busy ? "처리 중" : s->key_locked ? "암호화 설정 필요"
                                                             : "먼저 Wi-Fi에 연결하세요",
               phone_available(s), true);
    key_method(s, 380, "직접 입력", "기기의 터치 키보드로 입력하세요",
               !s->key_locked && !s->wifi.key_busy, false);
    label(s, 28, 530, -1, 20, INK, "휴대폰과 보드를 같은 Wi-Fi에 연결하세요.");
    label(s, 28, 572, -1, 17, MUTED, "QR 코드에는 API 키가 포함되지 않습니다.");
    if (!s->key_saved && s->wifi.has_key && !s->key_locked && !s->wifi.key_busy) {
        button(s, 24, 210, "암호화 저장", true, 0);
        button(s, 246, 210, "키 삭제", false, 0);
    } else if (s->key_saved || s->wifi.key_unreadable) {
        box(s, 24, 700, 432, 74, 18, TILE);
        label(s, 240, 737, 0, 20, s->key_locked || s->wifi.key_busy ? MUTED : ERROR,
              "이 기기에서 키 삭제");
    } else {
        label(s, 240, 737, 0, 17, MUTED, "대화 시작 시 API 사용료가 발생할 수 있어요");
    }
}

static void api_qr(ui_t *s)
{
    bool certificate = s->page == API_CERT;
    header(s, certificate ? "인증서 지문" : "휴대폰 등록");
    char countdown[16];
    snprintf(countdown, sizeof(countdown), "%02u:%02u", s->qr_seconds / 60, s->qr_seconds % 60);
    label(s, 448, 44, 1, 22, s->qr_seconds < 30 ? ERROR : accents[s->theme], countdown);
    if (certificate) {
        label(s, 240, 204, 0, 20, INK, "휴대폰의 인증서에서 SHA-256 지문을 비교하세요");
        box(s, 24, 260, 432, 206, 18, TILE);
        for (int i = 0; i < 16; ++i) {
            char group[5] = {0};
            memcpy(group, s->cert_hex + i * 4, 4);
            label(s, 90 + (i % 4) * 100, 288 + (i / 4) * 48, 0, 22, INK, group);
        }
        label(s, 240, 525, 0, 17, ERROR, "지문이 다르거나 확인할 수 없다면");
        label(s, 240, 565, 0, 17, MUTED, "등록을 취소하고 기기에서 직접 입력하세요");
    } else if (s->qr && s->qr_size >= 21 && s->qr_size <= 57) {
        // A full four-module white quiet zone, with no scaling interpolation.
        int scale = 400 / (s->qr_size + 8);
        int size = scale * (s->qr_size + 8);
        int x0 = (SIDE - size) / 2, y0 = 349 - size / 2;
        box(s, x0, y0, size, size, 0, 0xffff);
        for (int y = 0; y < s->qr_size; ++y)
            for (int x = 0; x < s->qr_size; ++x)
                if (s->qr[y * s->qr_size + x])
                    box(s, x0 + (x + 4) * scale, y0 + (y + 4) * scale, scale, scale, 0, 0);
        label(s, 240, 599, 0, 17, MUTED, "같은 Wi-Fi에서 스캔 후 인증서 지문을 확인하세요");
    } else {
        label(s, 240, 349, 0, 22, MUTED, "등록용 QR 코드를 준비하고 있어요");
    }
    button(s, 24, 210, "취소", false, 0);
    if (s->qr)
        button(s, 246, 210, certificate ? "QR 코드" : "인증서 지문", true, 0);
}

static void api_confirm(ui_t *s)
{
    bool deleting = s->page == API_DELETE;
    header(s, deleting ? "API 키 삭제" : "API 키 확인");
    label(s, 28, 260, -1, 24, INK, deleting ? "이 기기에서 키를 삭제할까요?"
          : s->from_phone ? "휴대폰에서 보낸 키가 맞나요?" : "입력한 키가 맞나요?");
    box(s, 24, 298, 432, 74, 16, TILE);
    label(s, 44, 334, -1, 20, MUTED, "마지막 4자");
    if (!deleting) {
        char length[24];
        size_t n = strlen(s->key_input);
        snprintf(length, sizeof(length), "총 %u자", (unsigned)n);
        label(s, 434, 334, 1, 17, MUTED, length);
    }
    size_t n = strlen(s->key_input);
    const char *tail = deleting ? s->key_tail : n >= 4 ? s->key_input + n - 4 : "";
    label(s, 240, 334, 0, 27, accents[s->theme], *tail ? tail : "----");
    label(s, 28, 413, -1, 20, INK, deleting ? "이 기기에서 다시 대화하려면 키가 필요합니다."
          : s->wifi.has_key ? "현재 키를 새 키로 교체해 암호화 저장합니다."
                            : "이 기기에 키를 암호화해 저장합니다.");
    label(s, 28, 454, -1, 17, MUTED, deleting ? "OpenAI 계정의 키는 유지됩니다."
          : s->from_phone ? "직접 보내지 않았다면 취소하세요."
                          : "키의 사용 권한은 대화를 시작할 때 확인합니다.");
    button(s, 24, 210, deleting || s->from_phone ? "취소" : "수정", false, 0);
    button(s, 246, 210, deleting ? "삭제" : s->wifi.has_key ? "교체 저장" : "저장", true, 0);
}

static void api_storage(ui_t *s)
{
    header(s, "암호화 저장");
    label(s, 28, 256, -1, 24, INK, "저장 전에 확인해 주세요");
    box(s, 24, 292, 432, 139, 18, TILE);
    label(s, 44, 324, -1, 20, INK, "이 보드는 암호화 키도 플래시에 보관합니다.");
    label(s, 44, 367, -1, 20, ERROR, "플래시 전체를 복사한 사람은");
    label(s, 44, 400, -1, 20, ERROR, "API 키를 복호화할 수 있습니다.");
    label(s, 28, 470, -1, 17, MUTED, "기기와 전체 백업 파일을 안전하게 보관하세요.");
    button(s, 24, 210, "취소", false, 0);
    button(s, 246, 210, "동의 후 저장", true, 0);
}

static bool can_submit(const ui_t *s)
{
    if (s->page == API_INPUT)
        return !s->key_locked && strlen(s->key_input) >= 16;
    size_t n = strlen(s->password);
    if (!n)
        return *s->ssid && !strcmp(s->ssid, s->wifi.saved_ssid);
    if (n == 64)
        for (size_t i = 0; i < n; ++i)
            if (!isxdigit((unsigned char)s->password[i]))
                return false;
    return n >= 8;
}

static void api_field(ui_t *s)
{
    const int slots = 14, step = 22;
    int n = strlen(s->key_input);
    int start = max(0, min(n - slots, s->key_pos - slots / 2));
    color_t accent = accents[s->theme];
    box(s, 16, 166, 448, 58, 15, TILE);
    if (n == 0) {
        label(s, 32, 194, -1, 20, MUTED, "OpenAI API 키 입력");
    } else {
        // Fixed cells make the cursor and visible window stable when masked.
        if (start > 0)
            label(s, 25, 193, 0, 17, MUTED, "<");
        if (n - start > slots)
            label(s, 354, 193, 0, 17, MUTED, ">");
        for (int i = 0; i < min(slots, n - start); ++i) {
            int x = 46 + i * step;
            if (s->reveal) {
                char letter[2] = {s->key_input[start + i], 0};
                label(s, x, 194, 0, 20, INK, letter);
            } else {
                dot(s, x, 195, 4, INK);
            }
        }
        box(s, 35 + (s->key_pos - start) * step, 181, 2, 27, 1, accent);
    }
    box(s, 365, 180, 1, 30, 0, EDGE);
    label(s, 414, 194, 0, 20, accent, s->reveal ? "숨기기" : "보기");
    box(s, 16, 225, 448, 36, 0, BG);
    char hint[64], count[20];
    snprintf(hint, sizeof(hint), "커서 위치 %d  ·  화살표로 이동", s->key_pos);
    label(s, 21, 242, -1, 17, MUTED, n < 16 ? "공백 없이 16자 이상 입력하세요" : hint);
    snprintf(count, sizeof(count), "%d / 511", n);
    label(s, 460, 242, 1, 17, can_submit(s) ? accent : MUTED, count);
    damage(s, 166, 261);
}

static void keyboard_field(ui_t *s)
{
    if (s->page == API_INPUT) {
        api_field(s);
        return;
    }
    color_t accent = accents[s->theme];
    int n = strlen(s->password);
    bool reuse = !n && can_submit(s);
    box(s, 16, 166, 448, 58, 15, TILE);
    if (!n) {
        label(s, 32, 194, -1, 20, MUTED, reuse ? "저장된 비밀번호 사용" : "Wi-Fi 비밀번호 입력");
    } else {
        int x = 32;
        if (s->reveal) {
            // Password input is printable ASCII. Draw its visible suffix in
            // place without copying the secret into another temporary buffer.
            const char *tail = s->password + n;
            while (tail > s->password) {
                const char *prev = tail - 1;
                const glyph_t *g = next_glyph(&prev, 22);
                if (!g || x + g->width > 350)
                    break;
                x += g->width;
                --tail;
            }
            label(s, 32, 194, -1, 22, INK, tail);
        } else {
            for (int i = 0; i < min(21, n); ++i, x += 15)
                dot(s, x + 5, 195, 4, INK);
        }
        box(s, x + 2, 183, 2, 24, 1, accent);
    }
    box(s, 365, 180, 1, 30, 0, EDGE);
    label(s, 414, 194, 0, 20, accent, s->reveal ? "숨기기" : "보기");

    box(s, 16, 225, 448, 36, 0, BG);
    bool invalid = n == 64 && !can_submit(s);
    const char *hint = invalid ? "64자는 0~9, A~F, a~f만 가능해요"
                       : reuse ? "비밀번호를 바꾸려면 새로 입력하세요"
                       : n < 8 ? "8자 이상  ·  연결되면 자동으로 저장됩니다"
                               : "연결되면 자동으로 저장됩니다";
    label(s, 21, 242, -1, 17, invalid ? ERROR : MUTED, hint);
    char count[16];
    snprintf(count, sizeof(count), "%d / 64", n);
    label(s, 460, 242, 1, 17, can_submit(s) ? accent : MUTED, count);
    damage(s, 166, 261);
}

enum { KEY_TOP = 296, KEY_HEIGHT = 96, SHIFT = 128, ERASE, SYMBOLS, CONNECT, PREV_CHAR, NEXT_CHAR };
typedef struct {
    int code, x, width;
} keyboard_key_t;

// One layout supplies both hit testing and rendering. Codes 32..126 are
// literal password bytes. The function keys are outside that range.
static keyboard_key_t keyboard_key(const ui_t *s, int row, int col)
{
    static const char *const lower[] = {"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm"};
    static const char *const symbols[] = {"!@#$%^&*", "()[]{}<>", "-_+=:;\"'", ",./?\\|`~"};
    static const keyboard_key_t bottom[] = {{SYMBOLS, 10, 92}, {' ', 102, 184}, {CONNECT, 286, 184}};
    static const keyboard_key_t edit[] = {{SYMBOLS, 10, 92}, {PREV_CHAR, 102, 92},
                                          {NEXT_CHAR, 194, 92}, {CONNECT, 286, 184}};
    if (row == 4 && s->page == API_INPUT)
        return col < 4 ? edit[col] : (keyboard_key_t){0};
    if (row == 4)
        return col < 3 ? bottom[col] : (keyboard_key_t){0};
    if (row >= 2 && col >= 9)
        return (keyboard_key_t){0};
    if (row == 3 && col == 8)
        return (keyboard_key_t){ERASE, 401, 69};
    if (s->symbols) {
        int span = row == 3 ? 391 : 460;
        int left = col * span / 8;
        return col < 8 ? (keyboard_key_t){symbols[row][col], 10 + left, (col + 1) * span / 8 - left}
                       : (keyboard_key_t){0};
    }
    if (row == 3 && !col)
        return (keyboard_key_t){SHIFT, 10, 69};
    int code = lower[row][col - (row == 3)];
    return (keyboard_key_t){s->uppercase ? toupper(code) : code, 10 + (row >= 2 ? 23 : 0) + col * 46, 46};
}

static void draw_key(ui_t *s, int row, keyboard_key_t k)
{
    int y = KEY_TOP + row * KEY_HEIGHT;
    color_t bg = TILE, fg = INK;
    char letter[2] = {(char)k.code, 0};
    const char *title = letter;
    int size = 24;
    if (k.code == CONNECT) {
        title = s->page == API_INPUT ? "다음" : "연결";
        size = 22;
        bg = can_submit(s) ? accents[s->theme] : EDGE;
        fg = can_submit(s) ? BG : MUTED;
    } else if (k.code == ' ' || k.code >= SHIFT) {
        bg = EDGE;
        size = k.code == SHIFT ? 17 : 20;
        title = k.code == ERASE ? "지움" : k.code == SHIFT ? "대문자"
                : k.code == SYMBOLS ? (s->symbols ? "ABC" : "!#+")
                : k.code == PREV_CHAR ? "←" : k.code == NEXT_CHAR ? "→" : "공백";
    }
    if ((k.code == SHIFT && s->uppercase) ||
        (k.code == s->pressed_key && (k.code != CONNECT || can_submit(s)))) {
        bg = accents[s->theme];
        fg = BG;
    }
    box(s, k.x + 2, y + 3, k.width - 4, KEY_HEIGHT - 6, 11, bg);
    label(s, k.x + k.width / 2, y + KEY_HEIGHT / 2 - 1, 0, size, fg, title);
    damage(s, y, y + KEY_HEIGHT);
}

static int keyboard_hit(const ui_t *s, int x, int y)
{
    if (y < KEY_TOP || y >= KEY_TOP + KEY_HEIGHT * 5)
        return 0;
    int row = (y - KEY_TOP) / KEY_HEIGHT;
    for (int col = 0; col < 10; ++col) {
        keyboard_key_t k = keyboard_key(s, row, col);
        if (!k.code)
            break;
        if (x >= k.x && x < k.x + k.width)
            return k.code;
    }
    return 0;
}

static void keyboard(ui_t *s, int only)
{
    if (!only)
        box(s, 0, KEY_TOP, SIDE, HEIGHT - KEY_TOP, 0, BG);
    for (int row = 0; row < 5; ++row) {
        for (int col = 0; col < 10; ++col) {
            keyboard_key_t k = keyboard_key(s, row, col);
            if (!k.code)
                break;
            if (!only || k.code == only)
                draw_key(s, row, k);
        }
    }
}

static void keyboard_page(ui_t *s)
{
    if (s->page == API_INPUT) {
        header(s, "API 키 입력");
        wifi_button(s, 285, 45, 82, "처음", INK);
        wifi_button(s, 376, 45, 82, "끝", INK);
    } else {
        header(s, "");
        ssid_label(s, 84, 44, 384, s->ssid, true);
    }
    label(s, 22, 123, -1, 20, INK, s->page == API_INPUT ? "OpenAI API 키" : "Wi-Fi 비밀번호");
    keyboard_field(s);
    keyboard(s, 0);
}


// The first phrase is the user's question. The rest play as streamed captions.
typedef struct {
    const char *code, *name, *description, *user, *assistant;
    const char *example[17];
} language_ui_t;

static const language_ui_t languages[LANG_COUNT] = {
    [LANG_KO] = {"KO", "한국어", "기본 언어", "나", "AI", {
        "노을은 왜 붉게 보이나요?",
        "해가 ", "질 때는 ", "햇빛이 ", "대기를 ", "더 길게 ", "통과해요. ",
        "그동안 ", "파란빛은 ", "여러 방향으로 ", "흩어지고, ", "붉은빛이 ",
        "우리 눈에 ", "더 많이 ", "도달하기 ", "때문이에요."
    }},
    [LANG_EN] = {"EN", "English", "영어", "Me", "AI", {
        "Why do sunsets look red?",
        "At sunset, ", "sunlight ", "travels ", "through ", "more of ", "the atmosphere. ",
        "Blue light ", "scatters ", "in all ", "directions, ", "so more ", "red light ",
        "reaches ", "our eyes."
    }},
    [LANG_JA] = {"JA", "日本語", "일본어", "私", "AI", {
        "夕日はなぜ赤く見えるの？",
        "夕方は、", "太陽の光が", "空気の中を", "長く", "通ります。", "青い光は",
        "いろいろな", "方向に", "散って、", "赤い光が", "私たちの", "目に",
        "届くからです。"
    }},
    [LANG_ZH] = {"ZH", "简体中文", "중국어 · 간체", "我", "AI", {
        "为什么夕阳看起来是红色的？",
        "日落时，", "阳光", "要穿过", "更厚的", "大气层。", "蓝光", "大多", "散向",
        "四周，", "所以", "到达", "我们眼睛的", "红光", "占比", "更高。"
    }},
    [LANG_ES] = {"ES", "Español", "스페인어", "Yo", "IA", {
        "¿Por qué se ve rojo el cielo al atardecer?",
        "Al atardecer, ", "la luz ", "del sol ", "recorre ", "más distancia ", "en la ",
        "atmósfera. ", "La luz azul ", "se dispersa ", "en todas ", "direcciones ",
        "y nos llega ", "más luz roja."
    }}
};

static const language_ui_t *language_ui(const ui_t *s)
{
    return &languages[s->language < LANG_COUNT ? s->language : LANG_KO];
}

enum { VISIBLE_LINES = 13 };

static bool closing_punctuation(unsigned code)
{
    switch (code) {
    case 0x3001: case 0x3002: // ideographic comma and full stop
    case 0x3009: case 0x300b: case 0x300d: case 0x300f: case 0x3011:
    case 0xff01: case 0xff09: case 0xff0c: case 0xff1a: case 0xff1b: case 0xff1f:
        return true;
    default:
        return false;
    }
}

static int layout(ui_t *s, int first_line)
{
    const live_transcript_t *t = &s->captions;
    const language_ui_t *lang = language_ui(s);
    bool wrap_words = s->language == LANG_EN || s->language == LANG_ES;
    int row_index = 0;
    for (unsigned i = 0; i < t->count;) {
        char text[LIVE_TRANSCRIPT_BLOCKS * LIVE_TRANSCRIPT_BYTES + 1];
        unsigned length = 0;
        const live_transcript_block_t *head = &t->blocks[i];
        const bool assistant = head->speaker == LIVE_SPEAKER_ASSISTANT;
        do {
            const live_transcript_block_t *b = &t->blocks[i];
            size_t n = strnlen(b->text, sizeof(b->text));
            memcpy(text + length, b->text, n);
            length += n;
            ++i;
        } while (i < t->count && t->blocks[i].speaker == head->speaker &&
                 t->blocks[i].start_ms <= (uint64_t)t->blocks[i - 1].end_ms + 1500);
        text[length] = 0;
        char *p = text;
        bool badge = true;
        while (*p) {
            while (*p == ' ' || *p == '\r' || *p == '\n' || *p == '\t')
                ++p;
            if (!*p)
                break;
            char *start = p, *previous = p, *space = NULL;
            int w = 0, word_start = 0;
            while (*p && *p != '\n' && *p != '\r') {
                if (*p == '\t')
                    *p = ' ';
                if (*p == ' ') {
                    space = p;
                    word_start = w;
                }
                const char *end = p;
                const glyph_t *g = next_glyph(&end, 24);
                if (g && w + g->width > 376 && p != start) {
                    if (space && (wrap_words || word_start >= 250))
                        p = space;
                    else if (previous != start && closing_punctuation(g->code))
                        p = previous;
                    break;
                }
                if (g)
                    w += g->width;
                previous = p;
                p = (char *)end;
            }
            if (first_line >= 0 && row_index >= first_line && row_index < first_line + VISIBLE_LINES) {
                int y = 117 + 34 * (row_index - first_line);
                color_t accent = accents[s->theme];
                if (badge || row_index == first_line) {
                    box(s, 22, y - 12, 41, 26, 8, assistant ? accent : EDGE);
                    label(s, 42, y, 0, 17, assistant ? BG : INK,
                          assistant ? lang->assistant : lang->user);
                }
                char saved = *p;
                *p = 0;
                label(s, 76, y, -1, 24, assistant ? INK : RGB(0xb2bed5), start);
                *p = saved;
            }
            ++row_index;
            badge = false;
        }
    }
    return row_index;
}

void ui_preview(ui_t *s, uint32_t now)
{
    s->page = PREVIEW;
    s->call = CLOSED;
    s->notice = NULL;
    s->preview_at = now;
    s->preview_step = 1;
    s->offset = s->max_offset = 0;
    memset(&s->captions, 0, sizeof(s->captions));
    s->captions.count = 1;
    s->captions.blocks[0].speaker = LIVE_SPEAKER_USER;
    snprintf(s->captions.blocks[0].text, LIVE_TRANSCRIPT_BYTES, "%s", language_ui(s)->example[0]);
    s->captions.blocks[1].speaker = LIVE_SPEAKER_ASSISTANT;
    ui_render(s);
}

static void reset_keyboard(ui_t *s)
{
    memset(s->password, 0, sizeof(s->password));
    memset(s->key_input, 0, sizeof(s->key_input));
    s->key_pos = 0;
    s->pressed_key = 0;
    s->uppercase = s->symbols = s->reveal = false;
}

static void reset_qr(ui_t *s)
{
    s->qr = NULL;
    s->qr_size = 0;
    s->qr_seconds = 0;
    memset(s->cert_hex, 0, sizeof(s->cert_hex));
    // A finger held on the QR page must not confirm an arriving key.
    if (s->pressed)
        s->stroke = true;
}

void ui_key_done(ui_t *s, bool ok)
{
    reset_qr(s);
    reset_keyboard(s);
    s->key_error = !ok;
    s->from_phone = false;
    s->saving_usb = false;
    s->page = API_KEYS;
    ui_render(s);
}

void ui_key_received(ui_t *s, const char *key, uint32_t now)
{
    if (s->page != API_QR && s->page != API_CERT)
        return;
    size_t n = 0;
    while (key && n < sizeof(s->key_input) && key[n] >= '!' && key[n] <= '~')
        ++n;
    if (s->key_locked || n < 16 || n >= sizeof(s->key_input) || key[n]) {
        ui_key_done(s, false);
        return;
    }
    reset_qr(s);
    memmove(s->key_input, key, n + 1);
    s->from_phone = true;
    s->password_activity = now;
    s->page = API_CONFIRM;
    ui_render(s);
}

void ui_wifi_submitted(ui_t *s, bool accepted)
{
    reset_keyboard(s);
    s->wifi_request_error = !accepted;
    s->page = WIFI_LIST;
    ui_render(s);
}

void ui_wifi_cancel(ui_t *s)
{
    if (s->page == WIFI_PASSWORD)
        ui_wifi_submitted(s, true);
}

static action_t scan_wifi(ui_t *s)
{
    s->page = WIFI_LIST;
    s->wifi_page = 0;
    s->wifi_request_error = false;
    ui_render(s);
    return s->wifi.scanning ? NONE : SCAN_WIFI;
}

static action_t wifi_list_input(ui_t *s, int x, int y, uint32_t now)
{
    if (x < 88 && y < 85) {
        s->page = SETTINGS;
        ui_render(s);
        return NONE;
    }
    if (x >= 307 && y < 78 && !s->wifi.scanning)
        return scan_wifi(s);
    // Never select a different row if results arrive while a finger is down.
    if (s->wifi_press_revision != s->wifi.revision || x < 16 || x > 464)
        return NONE;
    if (x >= 332 && y >= 85 && y <= 155 && *s->wifi.saved_ssid) {
        strcpy(s->ssid, s->wifi.saved_ssid);
        s->page = WIFI_FORGET;
        ui_render(s);
        return NONE;
    }
    const char *selected = NULL;
    if (x < 332 && y >= 85 && y <= 155 && *s->wifi.ssid) {
        selected = s->wifi.ssid;
    } else if (s->wifi.scanning || s->wifi.scan_error || s->wifi_request_error) {
        return NONE;
    } else if (y >= AP_TOP && y < AP_TOP + AP_HEIGHT * AP_ROWS) {
        unsigned index = s->wifi_page * AP_ROWS + (y - AP_TOP) / AP_HEIGHT;
        if (index < s->wifi.count)
            selected = s->wifi.aps[index].ssid;
    } else if (y >= 700 && y <= 777) {
        if (x < 150 && s->wifi_page)
            --s->wifi_page;
        else if (x >= 330 && (s->wifi_page + 1) * AP_ROWS < s->wifi.count)
            ++s->wifi_page;
        else
            return NONE;
        ui_render(s);
    }
    if (selected) {
        strcpy(s->ssid, selected);
        reset_keyboard(s);
        s->page = WIFI_PASSWORD;
        s->password_activity = now;
        ui_render(s);
    }
    return NONE;
}

static action_t key_page_input(ui_t *s, int x, int y, uint32_t now, bool back, bool bottom)
{
    bool right_button = bottom && s->start_x >= 246 && x >= 246;
    bool left_button = bottom && s->start_x <= 234 && x <= 234;
    switch (s->page) {
    case API_KEYS:
        if (back) {
            s->page = SETTINGS;
        } else if (s->key_locked || s->wifi.key_busy || x < 18 || x > 462 ||
                   s->wifi_press_revision != s->wifi.revision) {
            return NONE;
        } else if (y >= 264 && y <= 360 && phone_available(s)) {
            reset_qr(s);
            reset_keyboard(s);
            s->page = API_QR;
            ui_render(s);
            return START_QR;
        } else if (y >= 374 && y <= 470) {
            reset_keyboard(s);
            s->from_phone = false;
            s->password_activity = now;
            s->page = API_INPUT;
        } else if (bottom && (s->wifi.has_key || s->key_saved || s->wifi.key_unreadable)) {
            if (s->wifi.has_key && !s->key_saved) {
                if (left_button) {
                    if (!s->wifi.key_flash)
                        return SAVE_USB_KEY;
                    s->saving_usb = true;
                    s->page = API_STORAGE;
                    s->password_activity = now;
                    break;
                }
                if (!right_button)
                    return NONE;
            }
            s->page = API_DELETE;
            s->password_activity = now;
        } else {
            return NONE;
        }
        break;
    case API_CERT:
    case API_QR:
        if (left_button || (back && s->page == API_QR)) {
            ui_key_done(s, true);
            return STOP_QR;
        }
        if (!back && !(right_button && s->qr))
            return NONE;
        s->page = s->page == API_CERT ? API_QR : API_CERT;
        break;
    case API_STORAGE:
        if (right_button && !s->wifi.key_busy && !s->key_locked) {
            if (s->saving_usb && s->wifi.has_key && !s->key_saved)
                return SAVE_USB_KEY;
            if (!s->saving_usb && s->key_input[0])
                return SAVE_KEY;
        }
        if (left_button || back)
            ui_key_done(s, true);
        return NONE;
    case API_DELETE:
    case API_CONFIRM:
        if (right_button && !s->wifi.key_busy && !s->key_locked) {
            if (s->page == API_DELETE)
                return DELETE_KEY;
            if (!s->wifi.key_flash)
                return SAVE_KEY;
            s->saving_usb = false;
            s->page = API_STORAGE;
            s->password_activity = now;
            break;
        }
        if (!left_button && !back)
            return NONE;
        if (s->page == API_CONFIRM && !s->from_phone) {
            s->page = API_INPUT;
            s->password_activity = now;
        } else {
            ui_key_done(s, true);
            return NONE;
        }
        break;
    default:
        return NONE;
    }
    ui_render(s);
    return NONE;
}

static void edit_key(ui_t *s, int code)
{
    int n = strlen(s->key_input);
    int pos = s->key_pos;
    char *text = s->key_input;
    if (code == PREV_CHAR) {
        s->key_pos = max(0, pos - 1);
    } else if (code == NEXT_CHAR) {
        s->key_pos = min(n, pos + 1);
    } else if (code == ERASE && pos > 0) {
        memmove(text + pos - 1, text + pos, n - pos + 1);
        --s->key_pos;
    } else if (code >= '!' && code <= '~' && n < (int)sizeof(s->key_input) - 1) {
        memmove(text + pos + 1, text + pos, n - pos + 1);
        text[pos] = (char)code;
        ++s->key_pos;
    }
}

static action_t keyboard_input(ui_t *s, int x, int y, bool moved, uint32_t now)
{
    bool api = s->page == API_INPUT;
    int code = s->pressed_key;
    s->pressed_key = 0;
    if (code)
        keyboard(s, code);
    if (moved || code != keyboard_hit(s, x, y))
        return NONE;
    if (!code) {
        if (x < 88 && y < 80) {
            if (api)
                ui_key_done(s, true);
            else
                ui_wifi_cancel(s);
        } else if (api && y < 77 && x >= 280 && x < 465) {
            s->key_pos = x < 372 ? 0 : (int)strlen(s->key_input);
            keyboard_field(s);
        } else if (x >= 365 && y >= 166 && y <= 224) {
            s->reveal = !s->reveal;
            keyboard_field(s);
        }
        return NONE;
    }
    if (code == CONNECT) {
        if (!can_submit(s))
            return NONE;
        if (!api)
            return JOIN_WIFI;
        s->reveal = false;
        s->password_activity = now;
        s->page = API_CONFIRM;
        ui_render(s);
        return NONE;
    }
    if (code == SHIFT || code == SYMBOLS) {
        if (code == SHIFT)
            s->uppercase = !s->uppercase;
        else
            s->symbols = !s->symbols;
        keyboard(s, 0);
        return NONE;
    }
    bool valid = can_submit(s);
    size_t n = strlen(s->password);
    if (api) {
        edit_key(s, code);
    } else if (code == ERASE) {
        if (n)
            s->password[n - 1] = 0;
    } else if (n < sizeof(s->password) - 1) {
        s->password[n] = (char)code;
        s->password[n + 1] = 0;
    }
    keyboard_field(s);
    if (valid != can_submit(s))
        keyboard(s, CONNECT);
    return NONE;
}

void ui_tick(ui_t *s, uint32_t now)
{
    if (s->page == WIFI_PASSWORD || s->page == API_INPUT || s->page == API_CONFIRM ||
        s->page == API_DELETE || s->page == API_STORAGE) {
        if (now - s->password_activity >= 120000) {
            if (s->page == WIFI_PASSWORD) {
                if (s->pressed)
                    s->stroke = true;
                ui_wifi_cancel(s);
            } else {
                ui_key_done(s, true);
            }
        } else if (s->reveal && now - s->password_activity >= 5000) {
            s->reveal = false;
            keyboard_field(s);
        }
    }
    if (s->page == PREVIEW && now - s->preview_at >= 240 + (s->preview_step - 1) * 170) {
        const char *const *phrases = language_ui(s)->example;
        if (s->preview_step >= sizeof(languages[0].example) / sizeof(phrases[0]) ||
            !phrases[s->preview_step])
            return;
        char *out = s->captions.blocks[1].text;
        size_t used = strlen(out);
        snprintf(out + used, LIVE_TRANSCRIPT_BYTES - used, "%s", phrases[s->preview_step++]);
        s->captions.count = 2;
        ui_captions(s);
    }
}

static void volume_bar(ui_t *s, int y)
{
    const color_t a=accents[s->theme];
    char value[12];
    snprintf(value,sizeof(value),"%u%%", s->volume);
    box(s,24,y-38,432,76,23,TILE);
    box(s,46,y-6,10,13,2,INK);
    for(int i=0;i<10;i++) box(s,54+i,y-5-i,1,11+2*i,0,INK);
    for(int i=0;i<2;i++){
        int dx=69+i*6, h=4+i*4;
        line(s,dx,y-h,dx+2,y,1,s->volume ? INK : MUTED);
        line(s,dx,y+h,dx+2,y,1,s->volume ? INK : MUTED);
    }
    int width=(int)s->volume*244/100;
    box(s,100,y-4,244,9,4,RGB(0x39475d));
    box(s,100,y-4,width,9,4,a);
    dot(s,100+width,y,12,INK);
    label(s,430,y-1,1,22,INK,value);
    damage(s,y-38,y+38);
}

enum { LANGUAGE_HOME_Y = 452, LANGUAGE_SETTINGS_Y = 394,
       LANGUAGE_TOP = 140, LANGUAGE_HEIGHT = 98, LANGUAGE_STEP = 110 };

static void language_link(ui_t *s, int y)
{
    color_t a = accents[s->theme];
    box(s, 24, y - 29, 432, 58, 20, TILE);
    dot(s, 59, y, 14, a);
    dot(s, 59, y, 12, TILE);
    box(s, 52, y - 14, 15, 29, 7, a);
    box(s, 54, y - 12, 11, 25, 5, TILE);
    box(s, 46, y - 1, 27, 2, 1, a);
    label(s, 94, y - 1, -1, 22, INK, "대화 언어");
    label(s, 408, y - 1, 1, 20, a, language_ui(s)->name);
    chevron(s, 431, y);
}

static void language_page(ui_t *s)
{
    header(s, "대화 언어");
    label(s, 28, 104, -1, 20, s->language_error ? ERROR : MUTED,
          s->language_error ? "언어 저장 실패 · 다시 선택해 주세요" :
                              "다음 대화의 음성과 자막에 적용돼요");
    color_t a = accents[s->theme];
    for (int i = 0; i < LANG_COUNT; ++i) {
        const language_ui_t *lang = &languages[i];
        bool selected = lang == language_ui(s);
        int y = LANGUAGE_TOP + i * LANGUAGE_STEP;
        box(s, 24, y, 432, LANGUAGE_HEIGHT, 22, selected ? a : TILE);
        if (selected)
            box(s, 26, y + 2, 428, LANGUAGE_HEIGHT - 4, 20, blend(TILE, a, 1));
        box(s, 44, y + 24, 52, 50, 15, selected ? a : EDGE);
        label(s, 70, y + 48, 0, 20, selected ? BG : MUTED, lang->code);
        label(s, 118, y + 31, -1, 24, INK, lang->name);
        label(s, 118, y + 67, -1, 17, selected ? a : MUTED, lang->description);
        if (selected) {
            dot(s, 416, y + 49, 15, a);
            line(s, 409, y + 49, 414, y + 54, 1, BG);
            line(s, 414, y + 54, 423, y + 44, 1, BG);
        }
    }
    button(s, 24, 432, "완료", true, 0);
}

static void home(ui_t *s)
{
    color_t accent=accents[s->theme];
    static const int bars[]={10,22,32,19,10};
    for(int i=0;i<5;i++) box(s,28+7*i,46-bars[i]/2,4,bars[i],2,accent);
    label(s,73,44,-1,27,INK,"OpenAI Live");
    color_t state=s->net==READY ? accent : s->net==OFFLINE || s->net==CLOCK_ERROR ? ERROR : MUTED;
    box(s,317,22,139,48,24,TILE);
    dot(s,338,46,5,state);
    label(s,400,44,0,17,state,net_label[s->net]);
    const uint16_t *art=s->orbs + 340*246*s->theme;
    for(int y=0;y<307;y++) {
        const uint16_t *row=art+340*(y*4/5);
        for(int x=0;x<425;x++) s->pixels[(y+79)*SIDE+x+27]=row[x*4/5];
    }
    ui_motion_prime(s,232);
    const char *hint=!s->touch_ok ? "터치 연결을 확인해 주세요"
        : s->sdk==FAILED ? "음성 서비스를 시작하지 못했어요"
        : s->net==UNSET || s->net==OFFLINE ? "먼저 Wi-Fi에 연결해 주세요"
        : s->net!=READY ? "네트워크 연결을 준비하고 있어요"
        : !s->wifi.has_key ? "휴대폰이나 화면에서 API 키를 등록하세요"
        : "음성 대화 준비 중";
    label(s,240,393,0,available(s)?30:22,INK,available(s)?"무엇이든 물어보세요":hint);
    language_link(s, LANGUAGE_HOME_Y);
    volume_bar(s,530);
    box(s,24,600,432,84,26,accent);
    if(available(s)){
        box(s,162,621,17,27,8,BG);
        for(int i=-1;i<=1;i+=2) line(s,170+14*i,637,170+14*i,645,1,BG);
        line(s,156,645,164,653,1,BG);
        line(s,184,645,176,653,1,BG);
        line(s,164,653,176,653,1,BG);
        line(s,170,653,170,660,1,BG);
        line(s,164,660,176,660,1,BG);
        label(s,261,640,0,27,BG,"대화 시작");
    } else label(s,240,640,0,27,BG,s->net!=READY?"Wi-Fi 설정":"API 키 등록");
    button(s,24,210,"자막 미리보기",false,0);
    button(s,246,210,"설정",false,1);
}

static void settings(ui_t *s)
{
    header(s,"설정");
    color_t a=accents[s->theme];
    label(s,28,110,-1,17,MUTED,"연결");
    box(s,24,136,432,102,22,TILE);
    signal_bars(s,47,185,s->net==READY?-50:-80);
    label(s,94,164,-1,22,INK,"Wi-Fi");
    label(s,410,164,1,17,s->net==READY?a:MUTED,net_label[s->net]);
    if (*s->wifi.ssid) ssid_label(s,94,206,312,s->wifi.ssid,false);
    else label(s,94,206,-1,17,MUTED,"주변 네트워크 검색");
    chevron(s,431,186);
    box(s,24,252,432,102,22,TILE);
    lock_icon(s,59,303,a,TILE);
    label(s,94,281,-1,22,INK,"OpenAI API 키");
    label(s,94,324,-1,17,MUTED,"휴대폰 QR 등록 또는 직접 입력");
    label(s,410,282,1,17,s->key_saved?a:MUTED,key_status(s));
    chevron(s,431,305);
    language_link(s, LANGUAGE_SETTINGS_Y);
    volume_bar(s,470);
    box(s,24,526,432,102,22,TILE);
    label(s,46,557,-1,22,INK,"스피커와 마이크 검사");
    label(s,46,597,-1,17,s->tone==TONE_ERROR?ERROR:s->tone==TONE_SENT?a:MUTED,
          s->tone==TONE_PLAYING?"시험음을 재생하고 있어요":s->tone==TONE_SENT?"시험음 3개를 모두 확인했어요":
          s->tone==TONE_ERROR?"음량과 스피커 연결을 확인하세요":"시험음 3개를 재생하고 마이크로 확인해요");
    chevron(s,431,558);
    box(s,24,638,432,60,20,TILE);
    label(s,46,667,-1,22,INK,"애니메이션");
    label(s,344,667,1,17,s->motion_off?MUTED:a,s->motion_off?"꺼짐":"켜짐");
    box(s,362,650,70,36,18,s->motion_off?EDGE:a);
    dot(s,s->motion_off?381:413,668,13,s->motion_off?MUTED:BG);
    box(s,24,708,432,58,20,TILE);
    label(s,46,736,-1,22,INK,"USB 키보드 테스트");
    label(s,410,736,1,17,MUTED,"USB3");
    chevron(s,431,737);
    label(s,240,783,0,17,MUTED,"대화 중 음성이 전송되며 요금이 발생할 수 있어요");
}

void ui_captions(ui_t *s)
{
    if (s->export_panel) return;
    s->motion_center=0;
    box(s,0,86,SIDE,492,0,BG);
    int total=layout(s,-1), old=s->max_offset;
    s->max_offset=max(total-VISIBLE_LINES,0);
    if(s->offset) s->offset=min(s->max_offset,s->offset+max(s->max_offset-old,0));
    if(total) layout(s,s->max_offset-s->offset);
    else {
        const uint16_t *art=s->orbs+340*246*s->theme;
        for(int row=0;row<246;row++) memcpy(s->pixels+(row+124)*SIDE+70,art+row*340,680);
        if(s->page==CHAT && s->call==LISTENING) ui_motion_prime(s,247);
        label(s,240,407,0,27,INK,
            s->call==STARTING?"OpenAI Live에 연결 중":s->call==LISTENING?"질문을 말씀해 주세요":
            s->call==MUTED_MIC?"마이크가 꺼져 있어요":s->call==ENDING?"대화를 종료하고 있어요":
            s->call==INTERRUPTED?"연결을 확인해 주세요":"대화를 마쳤어요");
        if(s->call==LISTENING) label(s,240,454,0,20,accents[s->theme],language_ui(s)->name);
    }
    if(s->max_offset) {
        int size=max(12,436*VISIBLE_LINES/total);
        int top=98+(436-size)*(s->max_offset-s->offset)/s->max_offset;
        box(s,468,98,4,436,2,TILE);
        box(s,468,top,4,size,2,accents[s->theme]);
    }
    const char *hint=s->notice?s->notice:s->offset?"여기를 눌러 최신 자막으로 이동":
        s->max_offset?"아래로 쓸어 이전 자막 보기":s->page==PREVIEW?"예시 대화  ·  음성이 전송되지 않습니다":
        s->call==LISTENING?"마이크 켜짐  ·  음성 전송 중":s->call==MUTED_MIC?"마이크 꺼짐  ·  연결 유지 중":
        s->call==ENDING?"마이크를 끄고 연결을 종료하는 중입니다":"";
    label(s,240,558,0,17,s->call==INTERRUPTED?ERROR:MUTED,hint);
    damage(s,86,578);
}

void ui_chat_time(ui_t *s)
{
    if (s->export_panel) return;
    char timer[24];
    snprintf(timer,sizeof(timer),"%02u:%02u",s->duration/60,s->duration%60);
    box(s,362,46,96,30,0,BG);
    label(s,451,60,1,17,MUTED,timer);
    damage(s,46,76);
}

enum { EXPORT_X=24, EXPORT_Y=590, EXPORT_W=432, EXPORT_H=90 };

static bool export_visible(const ui_t *s)
{
    return s->page==CHAT && (s->call==FINISHED || s->call==INTERRUPTED);
}

static bool export_enabled(const ui_t *s)
{
    return s->export_state==EXPORT_READY || s->export_state==EXPORT_SENT ||
           s->export_state==EXPORT_ERROR;
}

static bool export_hit(const ui_t *s, int x, int y)
{
    return export_visible(s) && export_enabled(s) && s->touch_ok &&
           x>=EXPORT_X && x<EXPORT_X+EXPORT_W && y>=EXPORT_Y && y<EXPORT_Y+EXPORT_H;
}

static const char *export_hint(const ui_t *s)
{
    switch (s->export_state) {
    case EXPORT_WAITING: return "USB3 키보드를 연결하고 있어요";
    case EXPORT_EMPTY: return "출력할 대화가 없습니다";
    case EXPORT_READY: return "USB3 키보드 연결됨";
    case EXPORT_SENDING: return "키 입력 중";
    case EXPORT_SENT: return "키 입력 완료 · Mac에서 확인해 주세요";
    case EXPORT_ERROR: return "입력 중단 · Mac에서 확인해 주세요";
    default: return "USB3 단자에 Mac을 연결해 주세요";
    }
}

// Refresh only the status and actions when the cable or progress changes.
static void export_controls(ui_t *s)
{
    color_t a=accents[s->theme];
    bool enabled=export_enabled(s) && s->touch_ok;
    box(s,24,610,432,164,0,BG);
    if (s->export_state==EXPORT_SENDING) {
        unsigned progress=s->export_progress>100 ? 100 : s->export_progress;
        char pct[8];
        snprintf(pct,sizeof(pct),"%u%%",progress);
        label(s,28,632,-1,20,a,export_hint(s));
        label(s,452,632,1,20,a,pct);
        box(s,24,660,432,8,4,EDGE);
        if (progress) box(s,24,660,432*progress/100,8,4,a);
        box(s,24,700,432,74,22,RGB(0x552431));
        label(s,240,736,0,22,RGB(0xffb5ba),"입력 중지");
    } else {
        color_t c=s->export_state==EXPORT_ERROR ? ERROR : enabled ? a : MUTED;
        label(s,240,644,0,20,c,export_hint(s));
        button(s,24,210,s->export_state==EXPORT_SENT ? "닫기" : "취소",false,0);
        if (enabled) button(s,246,210,s->export_state==EXPORT_SENT ? "다시 입력" : "입력 시작",true,0);
        else {
            box(s,246,700,210,74,22,TILE);
            label(s,351,736,0,22,MUTED,"입력 시작");
        }
    }
    damage(s,610,774);
}

static void export_mode(ui_t *s, int y, bool selected, const char *title, const char *hint)
{
    color_t a=accents[s->theme];
    color_t fill=selected ? blend(TILE,a,1) : TILE;
    box(s,24,y,432,98,22,selected ? a : TILE);
    box(s,26,y+2,428,94,20,fill);
    label(s,46,y+30,-1,22,INK,title);
    label(s,46,y+67,-1,17,selected ? a : MUTED,hint);
    dot(s,420,y+49,12,selected ? a : MUTED);
    dot(s,420,y+49,10,fill);
    if (selected) dot(s,420,y+49,6,a);
}

static void export_panel(ui_t *s)
{
    color_t a=accents[s->theme];
    bool test=s->page==SETTINGS;
    header(s,test ? "USB 키보드 테스트" : "대화 내용 출력");
    label(s,452,44,1,17,MUTED,"USB3");
    if (s->language != LANG_KO) {
        label(s,28,110,-1,20,INK,"Mac에서 아래 입력 소스를 선택하세요");
        export_mode(s,144,true,"Unicode Hex Input","선택한 언어의 문자를 그대로 입력해요");
        label(s,28,292,-1,20,MUTED,"두벌식은 한국어 대화에서만 사용할 수 있어요");
    } else {
        label(s,28,110,-1,20,INK,"Mac에서 같은 입력 소스를 선택하세요");
        export_mode(s,144,!s->export_hex,"두벌식","영문은 한글 발음으로 입력해요");
        export_mode(s,254,s->export_hex,"Unicode Hex Input","한글과 영문을 함께 입력해요");
    }
    label(s,28,391,-1,17,MUTED,test ? "테스트 문구" : "입력할 내용");
    if (test) {
        box(s,24,419,432,72,22,TILE);
        label(s,240,454,0,22,INK,"한글 입력 123");
    } else {
        if (s->export_partial) label(s,452,391,1,17,ERROR,"대화 일부만 남아 있어요");
        box(s,24,419,432,72,22,TILE);
        box(s,s->export_full ? 240 : 29,424,211,62,18,blend(TILE,a,3));
        label(s,134,454,0,22,s->export_full ? MUTED : a,"요약");
        label(s,346,454,0,22,s->export_full ? a : MUTED,"전체 대화");
    }
    label(s,240,541,0,22,INK,"Mac에서 입력할 곳에 커서를 두세요");
    label(s,240,578,0,17,MUTED,"입력 중에는 키보드를 사용하지 마세요");
    export_controls(s);
}

void ui_export_bar(ui_t *s)
{
    if (!export_visible(s) && !(s->page==SETTINGS && s->export_panel)) return;
    if (s->pressed && s->export_armed!=s->export_state)
        s->export_armed=EXPORT_OFFLINE;
    if (s->export_panel) {
        export_controls(s);
        return;
    }
    bool enabled=export_enabled(s) && s->touch_ok;
    color_t accent=s->export_state==EXPORT_ERROR ? ERROR : accents[s->theme];
    color_t icon=enabled || s->export_state==EXPORT_SENDING ? accent : MUTED;
    const char *hint=s->export_partial && enabled ? "대화 일부만 출력할 수 있어요" : export_hint(s);

    box(s,EXPORT_X,EXPORT_Y,EXPORT_W,EXPORT_H,22,enabled ? accent : TILE);
    box(s,EXPORT_X+2,EXPORT_Y+2,EXPORT_W-4,EXPORT_H-4,20,
        enabled ? blend(TILE,accent,1) : TILE);
    // USB trident. Keep the title and device hint legible even when disabled.
    dot(s,64,635,24,BG);
    line(s,64,646,64,622,1,icon);
    line(s,60,626,64,621,1,icon);
    line(s,68,626,64,621,1,icon);
    dot(s,64,648,3,icon);
    line(s,64,642,54,635,1,icon);
    line(s,54,635,54,631,1,icon);
    dot(s,54,630,3,icon);
    line(s,64,637,74,631,1,icon);
    box(s,71,626,7,7,1,icon);
    label(s,103,618,-1,22,enabled ? INK : MUTED,"대화 내용 출력");
    label(s,103,650,-1,17,icon,hint);
    if (enabled) {
        line(s,426,627,434,635,1,accent);
        line(s,426,643,434,635,1,accent);
    }
    damage(s,EXPORT_Y,EXPORT_Y+EXPORT_H);
}

static void chat(ui_t *s)
{
    static const char *const state[]={"","연결 중","듣는 중","마이크 꺼짐","종료 중","종료됨","오류"};
    bool preview=s->page==PREVIEW;
    header(s,preview?"자막 미리보기":"실시간 자막");
    label(s,451,preview?44:30,1,20,s->call==INTERRUPTED?ERROR:accents[s->theme],
          preview?language_ui(s)->name:s->standby&&s->call==LISTENING?"음성 대기":state[s->call]);
    if(!preview) { ui_chat_time(s); ui_motion_indicator(s); }
    box(s,24,82,432,1,0,EDGE);
    ui_captions(s);
    if (export_visible(s)) ui_export_bar(s);
    else volume_bar(s,630);
    if(preview || s->call==INTERRUPTED || s->call==FINISHED){
        bool retry=!preview && s->call==INTERRUPTED && s->retryable;
        const char *action=preview?"다시 보기":retry?
            (available(s)?"다시 연결":"연결 대기"):"설정";
        button(s,24,210,action,retry && available(s),0);
        button(s,246,210,"홈으로",!retry,0);
    } else if(s->call==STARTING || s->call==ENDING){
        button(s,24,432,s->call==ENDING?"종료 중":"연결 취소",false,0);
    } else {
        button(s,24,210,s->call==MUTED_MIC?"마이크 켜기":"마이크 끄기",s->call==MUTED_MIC,0);
        box(s,246,700,210,74,22,RGB(0x552431));
        label(s,351,736,0,22,RGB(0xffb5ba),"대화 종료");
    }
}

void ui_render(ui_t *s)
{
    if (s->language >= LANG_COUNT) s->language = LANG_KO;
    s->motion_center=0;
    if(s->page!=CHAT || (s->call!=LISTENING && s->call!=MUTED_MIC))
        s->mic_level=s->speaker_level=0;
    if(s->call==MUTED_MIC) s->mic_level=0;
    for(int i=0;i<SIDE*HEIGHT;i++) s->pixels[i]=BG;
    if (s->export_panel && (s->page==SETTINGS || export_visible(s))) {
        export_panel(s);
        damage(s,0,HEIGHT);
        return;
    }
    s->export_panel=s->export_hex=s->export_full=false;
    switch(s->page){
    case HOME: home(s); break;
    case SETTINGS: settings(s); break;
    case LANGUAGE: language_page(s); break;
    case CHAT: case PREVIEW: chat(s); break;
    case WIFI_LIST: wifi_list(s); break;
    case WIFI_FORGET: wifi_forget(s); break;
    case WIFI_PASSWORD: case API_INPUT: keyboard_page(s); break;
    case API_KEYS: api_keys(s); break;
    case API_CERT: case API_QR: api_qr(s); break;
    case API_CONFIRM: case API_DELETE: api_confirm(s); break;
    case API_STORAGE: api_storage(s); break;
    }
    damage(s,0,HEIGHT);
}

static bool start_typing_hit(const ui_t *s, int x, int y)
{
    return s->touch_ok && export_enabled(s) && (s->page==SETTINGS || export_visible(s)) &&
           x>=246 && x<456 && y>=700 && y<774;
}

static action_t export_input(ui_t *s, int x, int y, bool down)
{
    bool back=x<88 && y<85;
    bool bottom=x>=24 && x<456 && y>=700 && y<774;
    bool sending=s->export_state==EXPORT_SENDING;
    if (down && !s->pressed) {
        s->pressed=true;
        s->dragging_volume=false;
        s->stroke=sending;
        s->start_x=x;
        s->start_y=y;
        s->export_armed=start_typing_hit(s,x,y) ? s->export_state : EXPORT_OFFLINE;
        // Stop on contact. Swallow this gesture even if typing stops before release.
        if (sending && (back || bottom)) return CANCEL_NOTES;
    }
    if (!s->pressed) return NONE;
    if (abs(s->start_x-x)>26 || abs(s->start_y-y)>26) s->stroke=true;
    if (!start_typing_hit(s,x,y) || s->export_state!=s->export_armed)
        s->export_armed=EXPORT_OFFLINE;
    if (down) return NONE;
    s->pressed=false;
    if (s->stroke || sending || !s->touch_ok) return NONE;
    if (s->export_armed!=EXPORT_OFFLINE) return EXPORT_NOTES;
    if (back || (bottom && x<234)) s->export_panel=false;
    else if (x<24 || x>=456) return NONE;
    else if (s->language==LANG_KO && y>=144 && y<242) s->export_hex=false;
    else if (s->language==LANG_KO && y>=254 && y<352) s->export_hex=true;
    else if (s->page==CHAT && y>=419 && y<491) s->export_full=x>=240;
    else return NONE;
    ui_render(s);
    return NONE;
}

static action_t language_input(ui_t *s, int x, int y, bool back)
{
    if (!s->touch_ok) return NONE;
    bool inside = x >= 24 && x < 456 && s->start_x >= 24 && s->start_x < 456;
    if ((back && s->start_x < 88 && s->start_y < 85) ||
        (inside && y >= 700 && y < 774 && s->start_y >= 700 && s->start_y < 774)) {
        s->page = s->language_return;
        s->language_error = false;
        ui_render(s);
        return NONE;
    }
    if (!inside || y < LANGUAGE_TOP) return NONE;
    unsigned row = (y - LANGUAGE_TOP) / LANGUAGE_STEP;
    int top = LANGUAGE_TOP + row * LANGUAGE_STEP;
    if (row >= LANG_COUNT || y >= top + LANGUAGE_HEIGHT ||
        s->start_y < top || s->start_y >= top + LANGUAGE_HEIGHT)
        return NONE;
    bool changed = row != s->language;
    s->language = row;
    s->language_error = false;
    ui_render(s);
    return changed ? SET_LANGUAGE : NONE;
}

action_t ui_input(ui_t *s, int x, int y, bool down, uint32_t now)
{
    if ((unsigned)x >= SIDE || (unsigned)y >= HEIGHT) {
        s->export_armed=EXPORT_OFFLINE;
        return NONE;
    }
    if (s->export_panel) return export_input(s,x,y,down);
    if (down) {
        bool newpress = !s->pressed;
        if (newpress) {
            s->export_armed=export_hit(s,x,y) ? s->export_state : EXPORT_OFFLINE;
            s->start_armed = available(s) && (s->page == HOME ||
                (s->page==CHAT && s->call==INTERRUPTED && s->retryable));
            s->start_x = x;
            s->start_y = y;
            s->stroke = false;
            if (s->page == WIFI_LIST || s->page == API_KEYS)
                s->wifi_press_revision = s->wifi.revision;
            if (s->page == WIFI_PASSWORD || s->page == API_INPUT) {
                s->password_activity = now;
                s->pressed_key = keyboard_hit(s, x, y);
                if (s->pressed_key)
                    keyboard(s, s->pressed_key);
            }
        }
        s->pressed = true;
        if (s->export_armed!=EXPORT_OFFLINE && !export_hit(s,x,y))
            s->export_armed=EXPORT_OFFLINE;

        int center = s->page==HOME ? 530 : s->page==SETTINGS ? 470 :
                     (s->page==CHAT || s->page==PREVIEW) && !export_visible(s) ? 630 : -100;
        if (newpress)
            s->dragging_volume = abs(y-center) <= 38 && x >= 82 && x <= 362;
        if (s->dragging_volume && !s->stroke && center>=0) {
            unsigned pct = (min(244,max(0,x-100))*100+122)/244;
            if (pct != s->volume) {
                s->volume = pct;
                volume_bar(s,center);
                return VOLUME_CHANGE;
            }
        }
        return NONE;
    }
    if (!s->pressed) return NONE;
    s->pressed = false;
    if (s->dragging_volume || s->stroke) return NONE;
    int dy = y - s->start_y;
    bool caption = s->page == CHAT || s->page == PREVIEW;
    if (caption && s->start_y >= 86 && s->start_y <= 574 && abs(dy) >= 30) {
        s->offset = min(s->max_offset, max(0, s->offset + dy / 30));
        ui_captions(s);
        return NONE;
    }
    bool moved = abs(s->start_x - x) > 26 || abs(dy) > 26 || s->stroke;
    if (s->page == WIFI_PASSWORD || s->page == API_INPUT)
        return keyboard_input(s, x, y, moved, now);
    if (moved)
        return NONE;
    bool back = x < 88 && y < 85;
    bool bottom = y >= 696 && y <= 779 && x >= 18 && x <= 462 && s->start_y >= 696;
    bool left = x < 240;
    if (s->page == LANGUAGE)
        return language_input(s, x, y, back);
    if (s->page == HOME || s->page == SETTINGS) {
        int center = s->page == HOME ? LANGUAGE_HOME_Y : LANGUAGE_SETTINGS_Y;
        if (x >= 24 && x < 456 && abs(y - center) < 29 &&
            s->start_x >= 24 && s->start_x < 456 && abs(s->start_y - center) < 29 && s->touch_ok) {
            s->language_return = s->page;
            s->page = LANGUAGE;
            ui_render(s);
            return NONE;
        }
    }
    if (s->page >= API_KEYS && s->page <= API_STORAGE)
        return key_page_input(s, x, y, now, back, bottom);
    if (s->page == WIFI_LIST)
        return wifi_list_input(s, x, y, now);
    if (s->page == WIFI_FORGET) {
        if (!back && !bottom)
            return NONE;
        bool confirm = bottom && !left && s->start_x >= 246 && x >= 246 &&
                       !strcmp(s->ssid, s->wifi.saved_ssid);
        s->page = WIFI_LIST;
        ui_render(s);
        return confirm ? FORGET_WIFI : NONE;
    }
    if (s->page == HOME) {
        if ((x >= 310 && y < 82) || (y >= 600 && y < 685 && s->net != READY))
            return scan_wifi(s);
        if (x>=24 && x<=456 && y>=600 && y<685 && s->start_y>=600 && s->start_y<685) {
            if (available(s)) return s->start_armed ? CALL : NONE;
            if (!s->wifi.has_key) s->page=API_KEYS;
        } else if (bottom && left) {
            ui_preview(s,now);
            return NONE;
        } else if (bottom) {
            s->page=SETTINGS;
        } else if (y>100 && y<380 && x>80 && x<400) {
            s->theme=(s->theme+1)%3;
        } else return NONE;
    } else if (s->page==SETTINGS) {
        if (back) s->page=HOME;
        else if (x<18 || x>462) return NONE;
        else if (y>=136 && y<238) return scan_wifi(s);
        else if (y>=252 && y<354) s->page=API_KEYS;
        else if (y>=526 && y<=628) return PLAY_TONE;
        else if (y>=638 && y<698) s->motion_off=!s->motion_off;
        else if (y>=708 && y<766 && s->start_y>=708 && s->start_y<766 && s->touch_ok) {
            s->export_hex=s->language!=LANG_KO;
            s->export_panel=true;
        } else return NONE;
    } else if (caption) {
        // Require the same actionable state at both ends of a real tap.
        if (export_hit(s,x,y) && s->export_armed==s->export_state) {
            s->export_hex=s->language!=LANG_KO;
            s->export_full=s->language!=LANG_KO;
            s->export_panel=true;
            ui_render(s);
            return NONE;
        }
        if (y>=537 && y<=576) {
            s->offset=0;
            ui_captions(s);
            return NONE;
        }
        if (!back && !bottom) return NONE;
        if (s->page==CHAT && s->call!=FINISHED && s->call!=INTERRUPTED) {
            if (s->call==ENDING) return NONE;
            if (back || s->call==STARTING || (x>=246 && s->start_x>=246)) return HANG_UP;
            if (x<=234 && s->start_x<=234)
                return s->call==MUTED_MIC ? UNMUTE_MIC : MUTE_MIC;
            return NONE;
        }
        if (!back && left && s->page==PREVIEW) {
            ui_preview(s,now);
            return NONE;
        }
        if (!back && left && s->page==CHAT && s->call==INTERRUPTED && s->retryable) {
            // Never accept a release from a prior mute gesture as a new call.
            return s->start_armed && available(s) && x>=24 && x<234 &&
                   s->start_x>=24 && s->start_x<234 && y>=700 && y<774 &&
                   s->start_y>=700 && s->start_y<774 ? CALL : NONE;
        }
        memset(&s->captions,0,sizeof(s->captions));
        s->page=back || !left ? HOME : SETTINGS;
    } else return NONE;
    ui_render(s);
    return NONE;
}
