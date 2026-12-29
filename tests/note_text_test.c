// Synthetic UTF-8 only. Link against firmware/main/note_text.c.
#include "note_text.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t archive[2*1024*1024];
static size_t used;
static char out[8192];
static bool cut;

static void put32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8 * i));
}

static void add(unsigned role, const char *text, unsigned start, unsigned end)
{
    size_t n = strlen(text);
    assert(used + 13 + n <= sizeof(archive));
    uint8_t *p = archive + used;
    *p = role;
    put32(p + 1, start);
    put32(p + 5, end);
    put32(p + 9, (uint32_t)n);
    memcpy(p + 13, text, n);
    used += 13 + n;
}

static void render_language(bool full, unsigned language)
{
    size_t n = note_text(out, sizeof(out), archive, used, full, language, &cut);
    assert(!cut && strlen(out) == n);
    for (size_t i = 0; i < n; ++i) assert((unsigned char)out[i] >= 32 && out[i] != 127);
}

static void render(bool full)
{
    render_language(full, LANG_KO);
}

static void excerpts(void)
{
    used = 0;
    add(0, "안녕하세요! 바질은 언제 ", 100, 150);
    add(1, "좋은 질문이에요. 햇볕이 잘 드는 ", 300, 500);
    add(0, "심나요?", 150, 240);
    add(1, "봄에 심으세요.", 500, 700);
    add(0, "바질로 결정했어요. 내일 씨", 3000, 3100);
    add(0, "앗을 살게요.", 3100, 3200);
    add(1, "네.", 4000, 4100);
    render(true);
    assert(!strcmp(out, "나: 안녕하세요! 바질은 언제 심나요? / 답: 좋은 질문이에요. 햇볕이 잘 드는 봄에 심으세요. / 나: 바질로 결정했어요. 내일 씨앗을 살게요. / 답: 네."));
    render(false);
    assert(!strcmp(out, "나: 바질은 언제 심나요? / 답: 햇볕이 잘 드는 봄에 심으세요. / 결정: 바질로 결정했어요. / 할 일: 내일 씨앗을 살게요."));

    used = 0;
    add(0, "안녕", 0, 0);
    add(0, "하세요!", 0, 0);
    add(1, "반갑습니다.", 0, 0);
    render(false);
    assert(!strcmp(out, "나: 안녕하세요! / 답: 반갑습니다."));

    used = 0;
    add(0, "버전 3.14로 확정됐나요?", 0, 0);
    add(1, "내일 다시 논의하기로 했어요. 제가 보내겠습니다.", 0, 0);
    add(0, "아직 고민 중입니다.", 0, 0);
    render(false);
    assert(strstr(out, "3.14") && !strstr(out, "결정: ") && !strstr(out, "할 일: "));

    used = 0;
    for (unsigned i = 0; i < 12; ++i) {
        add(0, "무엇을 사야 하나요?", 0, 0);
        add(1, "운동화를 준비하세요.", 0, 0);
    }
    render(false);
    assert(!strcmp(out, "나: 무엇을 사야 하나요? / 답: 운동화를 준비하세요."));
}

static void localized_notes(void)
{
    static const struct {
        unsigned language;
        const char *user, *assistant, *full, *summary, *uncertain, *ordinary;
    } samples[] = {
        {LANG_EN, "I decided to plant basil. I'll buy seeds.", "Great!",
         "Me: I decided to plant basil. I'll buy seeds. / AI: Great!",
         "AI: Great! / Decision: I decided to plant basil. / Task: I'll buy seeds.",
         "I will buy seeds if possible.",
         "Me: I will buy seeds if possible. / AI: I decided to plant basil."},
        {LANG_JA, "バジルに決めました。明日種を買います。", "いいですね！",
         "私：バジルに決めました。明日種を買います。 / AI：いいですね！",
         "AI：いいですね！ / 決定：バジルに決めました。 / やること：明日種を買います。",
         "もし晴れたら種を買います。",
         "私：もし晴れたら種を買います。 / AI：バジルに決めました。"},
        {LANG_ZH, "我决定种罗勒。我会买种子。", "好主意！",
         "我：我决定种罗勒。我会买种子。 / AI：好主意！",
         "AI：好主意！ / 决定：我决定种罗勒。 / 待办：我会买种子。",
         "我会买种子吗？",
         "我：我会买种子吗？ / AI：我决定种罗勒。"},
        {LANG_ES, "Decidí plantar albahaca. Voy a comprar semillas.", "¡Bien!",
         "Yo: Decidí plantar albahaca. Voy a comprar semillas. / IA: ¡Bien!",
         "IA: ¡Bien! / Decisión: Decidí plantar albahaca. / Tarea: Voy a comprar semillas.",
         "Voy a comprar semillas si puedo.",
         "Yo: Voy a comprar semillas si puedo. / IA: Decidí plantar albahaca."},
    };
    for (unsigned i = 0; i < sizeof(samples)/sizeof(samples[0]); ++i) {
        used = 0;
        add(0, samples[i].user, 0, 0);
        add(1, samples[i].assistant, 0, 0);
        render_language(true, samples[i].language);
        assert(!strcmp(out, samples[i].full));
        render_language(false, samples[i].language);
        assert(!strcmp(out, samples[i].summary));

        // Neither a tentative user utterance nor the assistant's own words
        // may be exported as a user commitment.
        used = 0;
        add(0, samples[i].uncertain, 0, 0);
        add(1, samples[i].user, 0, 0);
        render_language(false, samples[i].language);
        assert(!strcmp(out, samples[i].ordinary));
    }
    used = 0;
    add(0, "안녕", 0, 0);
    render_language(true, LANG_COUNT);
    assert(!strcmp(out, "나: 안녕"));
}

static void safe_bytes(void)
{
    used = 0;
    add(0, "\r\n\t\xed\x95", 1, 2);
    add(0, "\x9c글\x7f \t  123\u202e다음\u2028줄\x1b\x08", 2, 3);
    add(1, " \xed\xa0\x80 \xf0\x9f", 4, 5);
    add(1, "\x98\x82 ", 5, 6);
    render(true);
    assert(!strcmp(out, "나: 한글 123 다음 줄 / 답: 😂"));
    render(false);
    assert(!strcmp(out, "나: 한글 123 다음 줄 / 답: 😂"));
    size_t n = strlen(out);
    char small[256];
    for (unsigned mode = 0; mode <= 1; ++mode) {
        for (size_t cap = 1; cap <= n + 1; ++cap) {
            memset(small, 0x55, sizeof(small));
            size_t count = note_text(small, cap, archive, used, mode, LANG_KO, &cut);
            assert(count < cap && count == strlen(small));
            assert(small[cap] == 0x55 && cut == (cap <= n));
            assert(!memcmp(small, out, count));
            assert(((unsigned char)out[count] & 0xc0) != 0x80);
        }
    }
    assert(!note_text(NULL, 0, archive, used, false, LANG_KO, &cut) && cut);
    assert(!note_text(out, sizeof(out), archive, used - 1, true, LANG_KO, &cut) && cut && !*out);
    assert(!note_text(out, sizeof(out), NULL, 0, true, LANG_KO, &cut) && !cut);
    archive[0] = 2;
    assert(!note_text(out, sizeof(out), archive, used, false, LANG_KO, &cut) && cut);
    archive[0] = 0;
    put32(archive + 9, UINT32_MAX);
    assert(!note_text(out, sizeof(out), archive, used, true, LANG_KO, &cut) && cut);
}

static void long_session(void)
{
    used = 0;
    for (int i = 1; i <= 12000; ++i) {
        char line[96];
        snprintf(line, sizeof(line), "준비물 %d은 무엇인가요?", i);
        add(0, line, 0, 0);
        snprintf(line, sizeof(line), "%d번 물건을 가져오세요.", i);
        add(1, line, 0, 0);
    }
    assert(used > 1024 * 1024);
    render(false);
    assert(strstr(out, "준비물 1은") && strstr(out, "12000번 물건"));
    assert(strstr(out, "준비물 6"));
    assert(strlen(out) < 2560);
    assert(note_text(out, sizeof(out), archive, used, true, LANG_KO, &cut) > 0 && cut);
    used = 0;
    for (unsigned i = 0; i < 35000; ++i) add(0, "긴 내용입니다 ", 0, 0);
    add(0, ". 내일 전화하겠습니다.", 0, 0);
    render(false);
    assert(strstr(out, "...") && strstr(out, "할 일: 내일 전화하겠습니다."));
}

int main(void)
{
    excerpts();
    localized_notes();
    safe_bytes();
    long_session();
    puts("PASS: notes in five languages, interleaved deltas, safe UTF-8, truncation and long sessions");
    return 0;
}
