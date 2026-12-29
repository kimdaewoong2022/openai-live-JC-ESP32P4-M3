#include "hid_text.h"
#include <string.h>

enum { SHIFT = 0x02, OPTION = 0x04 };

// One-byte progress on invalid UTF-8. NUL stops the continuation loop.
static uint32_t scalar(const uint8_t *s, size_t *used)
{
    unsigned lead = s[0];
    *used = 1;
    if (lead < 0x80) return lead;
    if (lead < 0xc2 || lead > 0xf4) return '?';
    unsigned n = lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
    uint32_t ch = lead & (0x7fu >> n);
    for (unsigned i = 1; i < n; ++i) {
        if ((s[i] & 0xc0) != 0x80) return '?';
        ch = (ch << 6) | (s[i] & 63);
    }
    if ((n == 3 && ch < 0x800) || (n == 4 && ch < 0x10000) ||
        (ch >= 0xd800 && ch <= 0xdfff) || ch > 0x10ffff)
        return '?';
    *used = n;
    return ch;
}

// Single-line text only. Fold controls, line separators, bidi overrides
// and Apple's private function-key characters to ordinary spaces.
static uint32_t printable(uint32_t c)
{
    if (c <= 0x20 || (c >= 0x7f && c <= 0xa0) || c == 0xad ||
        c == 0x61c || c == 0x1680 || (c >= 0x2000 && c <= 0x200b) ||
        c == 0x200e || c == 0x200f || (c >= 0x2028 && c <= 0x202f) ||
        c == 0x205f || (c >= 0x2060 && c <= 0x206f) || c == 0x3000 ||
        (c >= 0xf700 && c <= 0xf8ff) || c == 0xfeff)
        return ' ';
    return c;
}

static uint8_t digit(unsigned n)
{
    return n ? (uint8_t)(0x1e + n - 1) : 0x27;
}

static size_t hex_keys(uint32_t ch, uint8_t *keys, uint8_t *mods)
{
    unsigned n = 4;
    if (ch > 0xffff) {
        ch -= 0x10000;
        ch = ((0xd800u + (ch >> 10)) << 16) | (0xdc00u + (ch & 1023));
        n = 8;
    }
    for (unsigned i = 0; i < n; ++i) {
        unsigned v = (ch >> (4 * (n - i - 1))) & 15;
        keys[i] = v < 10 ? digit(v) : 0x04 + v - 10;
        mods[i] = OPTION;
    }
    return n;
}

// US physical key labels, capitals indicate Shift.
static const char initial[] = "rRseEfaqQtTdwWczxvg";
static const char vowel[][3] = {
    "k","o","i","O","j","p","u","P","h","hk","ho","hl","y",
    "n","nj","np","nl","b","m","ml","l"
};
static const char final[][3] = {
    "","r","R","rt","s","sw","sg","e","f","fr","fa","fq","ft","fx",
    "fv","fg","a","q","qt","t","T","d","w","c","z","x","v","g"
};
static const char compatibility[][3] = {
    "r","R","rt","s","sw","sg","e","E","f","fr","fa","fq","ft","fx",
    "fv","fg","a","q","Q","qt","t","T","d","w","W","c","z","x","v","g"
};
// Spell Latin letters aloud without switching input sources.
// A..Z = 에이 비 씨 디 이 에프 지 에이치 아이 제이 케이 엘 엠 엔 오 피 큐
//        알 에스 티 유 브이 더블유 엑스 와이 제트
static const char spoken[][8] = {
    "dpdl","ql","Tl","el","dl","dpvm","wl","dpdlcl","dkdl","wpdl",
    "zpdl","dpf","dpa","dps","dh","vl","zb","dkf","dptm","xl",
    "db","qmdl","ejqmfdb","dprtm","dhkdl","wpxm"
};

static size_t letters(const char *s, uint8_t *keys, uint8_t *mods)
{
    size_t n = 0;
    while (s[n]) {
        bool shift = s[n] >= 'A' && s[n] <= 'Z';
        keys[n] = 0x04 + s[n] - (shift ? 'A' : 'a');
        mods[n] = shift ? SHIFT : 0;
        ++n;
    }
    return n;
}

static uint8_t symbol(uint32_t c, uint8_t *mod)
{
    *mod = 0;
    if (c == ' ') return 0x2c;
    if (c >= '0' && c <= '9') return digit(c - '0');
    if (c < 128) {
        static const char plain[] = "\x60-=[]\\;',./";
        static const char upper[] = "~_+{}|:\"<>?";
        static const char number[] = "!@#$%^&*()";
        static const uint8_t id[] = {
            0x35,0x2d,0x2e,0x2f,0x30,0x31,0x33,0x34,0x36,0x37,0x38
        };
        const char *p = strchr(plain, (int)c);
        if (p) return id[p - plain];
        *mod = SHIFT;
        p = strchr(upper, (int)c);
        if (p) return id[p - upper];
        p = strchr(number, (int)c);
        if (p) return 0x1e + (p - number);
    }
    *mod = SHIFT;
    return 0x38; // ? for text unavailable with the Korean layout.
}

size_t hid_text_unit(const char *utf8, bool hex, uint8_t keys[8],
                     uint8_t mods[8], size_t *used)
{
    if (!used) return 0;
    *used = 0;
    if (!utf8 || !*utf8 || !keys || !mods) return 0;
    uint32_t c = printable(scalar((const uint8_t *)utf8, used));
    if (hex) return hex_keys(c, keys, mods);

    // Unicode modern Hangul syllables: 19 initials × 21 vowels × 28 tails.
    if (c >= 0xac00 && c <= 0xd7a3) {
        unsigned index = c - 0xac00;
        char first[] = {initial[index / (21 * 28)], 0};
        size_t n = letters(first, keys, mods);
        n += letters(vowel[index / 28 % 21], keys + n, mods + n);
        return n + letters(final[index % 28], keys + n, mods + n);
    }
    if (c >= 0x1100 && c <= 0x1112) {
        char first[] = {initial[c - 0x1100], 0};
        return letters(first, keys, mods);
    }
    if (c >= 0x1161 && c <= 0x1175) return letters(vowel[c - 0x1161], keys, mods);
    if (c >= 0x11a8 && c <= 0x11c2) return letters(final[c - 0x11a7], keys, mods);
    if (c >= 0x3131 && c <= 0x314e) return letters(compatibility[c - 0x3131], keys, mods);
    if (c >= 0x314f && c <= 0x3163) return letters(vowel[c - 0x314f], keys, mods);

    if (c >= 0xff01 && c <= 0xff5e) c -= 0xfee0;
    if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    if (c >= 'A' && c <= 'Z') return letters(spoken[c - 'A'], keys, mods);
    switch (c) {
    case 0x2018: case 0x2019: c = '\''; break;
    case 0x201c: case 0x201d: case 0x300c: case 0x300d: c = '"'; break;
    case 0x2010: case 0x2011: case 0x2013: case 0x2014: case 0x2212: c = '-'; break;
    case 0xb7: case 0x2022: case 0x3001: c = ','; break;
    case 0x3002: c = '.'; break;
    case 0x2026:
        memset(keys, 0x37, 3);
        memset(mods, 0, 3);
        return 3;
    case 0x20a9: return letters("dnjs", keys, mods); // 원
    }
    keys[0] = symbol(c, mods);
    return 1;
}
