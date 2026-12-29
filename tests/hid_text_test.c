// Offline only. Decode printable HID reports back into US physical labels.
#include "hid_text.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static char keycap(unsigned key, unsigned mod)
{
    assert(mod == 0 || mod == 2 || mod == 4);
    if (mod == 4)
        assert((key >= 4 && key <= 9) || (key >= 0x1e && key <= 0x27));
    if (key >= 4 && key <= 29) return (mod == 2 ? 'A' : 'a') + key - 4;
    if (key >= 0x1e && key <= 0x27)
        return (mod == 2 ? "!@#$%^&*()" : "1234567890")[key - 0x1e];
    assert(key >= 0x2c && key <= 0x38 && key != 0x32);
    return (mod == 2 ? " _+{}| :\"~<>?" : " -=[]\\ ;'\x60,./")[key - 0x2c];
}

static size_t labels(const char *s, bool hex, char *out, size_t size)
{
    size_t pos = 0;
    for (;;) {
        uint8_t keys[8], mods[8];
        size_t used = 42;
        size_t count = hid_text_unit(s, hex, keys, mods, &used);
        if (!*s) {
            assert(used == 0 && count == 0);
            out[pos] = 0;
            return pos;
        }
        assert(count && count <= 8 && used && used <= 4 && pos + count < size);
        assert(!hex || count == 4 || count == 8);
        for (size_t i = 0; i < count; i++) {
            assert(hex ? mods[i] == 4 : mods[i] == 0 || mods[i] == 2);
            out[pos++] = keycap(keys[i], mods[i]);
        }
        s += used;
    }
}

static void check(const char *s, bool hex, const char *want)
{
    char out[256];
    labels(s, hex, out, sizeof out);
    if (strcmp(out, want))
        fprintf(stderr, "expected %s, got %s\n", want, out);
    assert(strcmp(out, want) == 0);
}

static size_t encode(unsigned c, char *p)
{
    size_t n = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    p[n] = 0;
    for (size_t i = n - 1; i; i--) {
        p[i] = (char)(0x80 | (c & 63));
        c >>= 6;
    }
    p[0] = (char)(c | ((unsigned[]){0, 0, 0xc0, 0xe0, 0xf0})[n]);
    return n;
}

static void all_scalars(void)
{
    for (unsigned c = 1; c < 0x110000; c++) {
        if (c >= 0xd800 && c <= 0xdfff) continue;
        char s[5], hex[9], direct[9];
        size_t length = encode(c, s);
        size_t n = labels(s, false, direct, sizeof direct);
        size_t digits = labels(s, true, hex, sizeof hex);
        assert(digits == (c <= 0xffff ? 4 : 8));
        unsigned units = 0;
        for (size_t i = 0; i < digits; ++i)
            units = units * 16 + (hex[i] <= '9' ? hex[i] - '0' : hex[i] - 'a' + 10);
        if (digits == 8) {
            assert((units & 0xfc00fc00u) == 0xd800dc00u);
            assert(c == 0x10000 + ((units >> 16) & 1023) * 1024 + (units & 1023));
        } else if (units != c) {
            assert(units == ' ' && !strcmp(direct, " "));
        }
        if (c >= 0xac00 && c <= 0xd7a3) {
            assert(n >= 2 && n <= 5 && length == 3 && units == c);
            // NFD Jamo and precomposed syllables must map to identical keys.
            unsigned v = c - 0xac00;
            char nfd[10];
            encode(0x1100 + v / 588, nfd);
            encode(0x1161 + v % 588 / 28, nfd + 3);
            if (v % 28) encode(0x11a7 + v % 28, nfd + 6);
            check(nfd, false, direct);
        }
    }
}

int main(void)
{
    check("", false, "");
    check("안녕하세요!", false, "dkssudgktpdy!");
    check("나: 한글 / 답: 값", false, "sk: gksrmf / ekq: rkqt");
    check("괜찮아요? 꽤 뛴 힣", false, "rhoscksgdkdy? Rho Enls glg");
    check("앉아 읽고 꿈 옳 닭 없음", false, "dkswdk dlfrrh Rna dhfg ekfr djqtdma");
    check("왜 책 모임 돼요 얘기 예의 꽧", false, "dho cor ahdla ehody dOrl dPdml Rhort");
    check("ㄱㄲㄳㄵㅄㅗㅘㅙㅚㅝㅞㅟㅢ", false, "rRrtswqthhkhohlnjnpnlml");
    const char *symbols = " 0123456789!@#$%^&*()-_+=[]{}\\|;:'\"./<>?,\x60~";
    check(symbols, false, symbols);
    check("“한글” … ₩３，４００。🙂", false, "\"gksrmf\" ... dnjs3,400.?");
    char name_keys[256];
    labels("에이비씨디이에프지에이치아이제이케이엘엠엔오피큐알에스티유브이더블유엑스와이제트",
           false, name_keys, sizeof name_keys);
    check("ABCDEFGHIJKLMNOPQRSTUVWXYZ", false, name_keys);
    check("abcdefghijklmnopqrstuvwxyz", false, name_keys);
    check("한글 AI-1🙂", true, "d55cae00002000410049002d0031d83dde42");
    check("\n\r\t\b\x1b\x7f", false, "      ");
    check("\n\r\t\b\x1b\x7f", true, "002000200020002000200020");
    check("\u2028\u2029\u202e\u2066\uf700\ufeff", true, "002000200020002000200020");
    check("\xf0\x9f\x99", false, "???");
    check("\xc0\x80\xed\xa0\x80\xf4\x90\x80\x80", false, "?????????");
    check("\xef", true, "003f");
    all_scalars();
    puts("PASS printable HID labels, all 11,172 Hangul syllables, Unicode scalars, malformed UTF-8");
}
