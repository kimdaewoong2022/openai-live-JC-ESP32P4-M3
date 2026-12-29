// Selected sentences reference the sealed caption archive. RAM usage stays
// constant, even for a conversation longer than the display's rolling history.
#include "note_text.h"
#include <string.h>

enum { HEADER = 13, USER = 0, ASSISTANT = 1, SENTENCE = 241 };

static uint32_t u32(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static const uint8_t *after(const uint8_t *p)
{
    return p + HEADER + u32(p + 9);
}

static bool valid(const uint8_t *p, size_t size)
{
    while (size) {
        if (size < HEADER || p[0] > ASSISTANT) return false;
        size_t n = u32(p + 9);
        if (!n || n > size - HEADER) return false;
        p += HEADER + n;
        size -= HEADER + n;
    }
    return true;
}

// Two cursors keep interleaved subtitle updates together. Apply the screen's
// 1.5 s grouping rule. Untimed, alternating speakers form separate turns.
typedef struct {
    const uint8_t *p, *end, *limit;
    unsigned role;
} reader_t;

static reader_t turn(const uint8_t **cursor, const uint8_t *limit)
{
    const uint8_t *first = *cursor;
    reader_t r = {first + HEADER, after(first), limit, *first};
    uint32_t start = u32(first + 1), end = u32(first + 5);
    bool intervening = false;
    for (const uint8_t *p = r.end; p < limit; p = after(p)) {
        if (*p != r.role) {
            intervening = true;
            continue;
        }
        uint32_t a = u32(p + 1), b = u32(p + 5);
        if ((intervening && !a && !b) || a < start || (a > end && a - end > 1500)) {
            r.limit = p;
            break;
        }
        if (b > end) end = b;
        intervening = false;
    }
    *cursor = r.limit;
    return r;
}

static int next_byte(reader_t *r)
{
    while (r->p == r->end) {
        const uint8_t *record = r->end;
        if (record == r->limit) return -1;
        r->end = after(record);
        r->p = *record == r->role ? record + HEADER : r->end;
    }
    return *r->p++;
}

// Decode across delta boundaries. Never pass Return, Tab, control characters,
// directional overrides or Unicode line separators to the keyboard encoder.
static unsigned glyph(reader_t *r, char bytes[4])
{
    int first = next_byte(r);
    if (first < 0) return 0;
    bytes[0] = (char)first;
    if (first >= 33 && first <= 126) return 1;
    if (first >= 0xc2 && first <= 0xf4) {
        unsigned n = first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
        uint32_t cp = (unsigned)first & (0x7f >> n);
        for (unsigned i = 1; i < n; ++i) {
            int b = next_byte(r);
            if (b < 0x80 || b > 0xbf) {
                if (b >= 0) --r->p;
                cp = 0;
                break;
            }
            bytes[i] = (char)b;
            cp = (cp << 6) | (b & 0x3f);
        }
        if (cp > 0xa0 && (n != 3 || cp >= 0x800) && (n != 4 || cp >= 0x10000) &&
            cp <= 0x10ffff && !(cp >= 0xd800 && cp <= 0xdfff) && cp != 0x061c &&
            !(cp >= 0x2000 && cp <= 0x200f) && !(cp >= 0x2028 && cp <= 0x202f) &&
            !(cp >= 0x2060 && cp <= 0x206f) && cp != 0x3000 && cp != 0xfeff)
            return n;
    }
    bytes[0] = ' ';
    return 1;
}

typedef struct {
    char *dst;
    size_t used, capacity;
    bool cut;
} output_t;

static bool put(output_t *out, const char *s, size_t n)
{
    if (out->cut || n >= out->capacity - out->used) {
        out->cut = true;
        return false;
    }
    memcpy(out->dst + out->used, s, n);
    out->used += n;
    return true;
}

typedef struct {
    reader_t start;
    unsigned length, score;
    uint32_t hash;
    bool clipped;
} excerpt_t;

static void emit(output_t *out, const char *label, reader_t r, size_t length)
{
    bool space = false, started = false;
    char bytes[4];
    unsigned n;
    while (length && (n = glyph(&r, bytes))) {
        if (*bytes == ' ') {
            space = started;
            continue;
        }
        if (!started) {
            size_t prefix = (out->used ? 3 : 0) + strlen(label);
            if (prefix + n >= out->capacity - out->used) { out->cut = true; return; }
            if (out->used) put(out, " / ", 3);
            put(out, label, strlen(label));
            started = true;
        }
        if (n + space > length) return;
        if (space && !put(out, " ", 1)) return;
        if (!put(out, bytes, n)) return;
        length -= n + space;
        space = false;
    }
}

static void show(output_t *out, const char *label, const excerpt_t *item)
{
    if (!item->length || out->cut) return;
    emit(out, label, item->start, item->length);
    if (item->clipped) put(out, "...", 3);
}

typedef struct {
    const char *role[2], *decision_label, *task_label;
    const char *const *decisions, *const *tasks, *const *uncertain;
    const char *const *questions, *const *useful, *const *filler;
} note_language_t;

// Only explicit user phrases earn a decision or task label. These lists are
// intentionally short. Unrecognized phrases remain ordinary excerpts.
#define TERMS(...) (const char *const[]){__VA_ARGS__, NULL}
static const note_language_t languages[LANG_COUNT] = {
    [LANG_KO] = {
        {"나: ", "답: "}, "결정: ", "할 일: ",
        TERMS("기로 했어요", "기로 했습니다", "기로 해요", "기로 하겠습니다", "기로 합시다",
              "결정했어요", "결정했습니다", "결정합니다", "확정했어요", "확정됐습니다",
              "로 정했습니다", "로 정했어요", "로 정할게요", "로 하죠", "로 할게요"),
        TERMS("하겠습니다", "사겠습니다", "가겠습니다", "보내겠습니다", "찾겠습니다",
              "읽겠습니다", "맡겠습니다", "만들겠습니다", "알리겠습니다", "드리겠습니다",
              "해야 합니다", "해야 해요", "해야겠어요", "할 예정입니다", "할게", "보낼게"),
        TERMS("아직", "미정", "했지만", "했다고", "하겠다고", "고민", "예를 들", "한다면", "할까요"),
        TERMS("어떻게", "무엇", "언제", "어떤", "얼마", "왜 ", "알려", "해 줘", "부탁"),
        TERMS("먼저", "중요", "핵심", "추천", "방법", "때문", "따라서", "필요", "세요", "됩니다"),
        TERMS("네", "예", "음", "응", "안녕", "안녕하세요", "반갑습니다", "고마워요",
              "감사합니다", "좋아요", "좋습니다", "알겠습니다", "무엇을 도와드릴까요")
    },
    [LANG_EN] = {
        {"Me: ", "AI: "}, "Decision: ", "Task: ",
        TERMS("i decided ", "we decided ", "i've decided ", "we've decided ", "i chose "),
        TERMS("i will ", "i'll ", "i need to ", "we will ", "we'll "),
        TERMS(" if ", "maybe", "perhaps", " not ", " never ", " whether "),
        TERMS("how ", "why ", "when ", "what ", "please "),
        TERMS("first", "because", "recommend", "important", "need to"),
        TERMS("hi", "hello", "thanks", "thank you", "ok", "yes", "no")
    },
    [LANG_JA] = {
        {"私：", "AI："}, "決定：", "やること：",
        TERMS("ことにしました", "ことに決めました", "に決めました", "に決定しました"),
        TERMS("送ります", "買います", "準備します", "確認します", "連絡します", "する予定です"),
        TERMS("もし", "たぶん", "かも", "なら", "たら", "例えば"),
        TERMS("どう", "なぜ", "いつ", "教えて"),
        TERMS("まず", "大切", "おすすめ", "必要"),
        TERMS("はい", "こんにちは", "ありがとうございます", "わかりました")
    },
    [LANG_ZH] = {
        {"我：", "AI："}, "决定：", "待办：",
        TERMS("我决定", "我们决定", "我选定", "我们选定"),
        TERMS("我会", "我来", "我需要", "我打算", "我们会"),
        TERMS("如果", "也许", "可能", "还没", "不会", "是否", "不再"),
        TERMS("怎么", "为什么", "什么", "请问"),
        TERMS("首先", "重要", "建议", "需要", "因为"),
        TERMS("你好", "好的", "谢谢", "明白了")
    },
    [LANG_ES] = {
        {"Yo: ", "IA: "}, "Decisión: ", "Tarea: ",
        TERMS("he decidido ", "hemos decidido ", "decidí ", "decidimos ", "elegí "),
        TERMS("voy a ", "tengo que ", "necesito ", "vamos a "),
        TERMS(" si ", " no ", "quizás", "tal vez", "puede que"),
        TERMS("cómo ", "cuándo ", "por qué ", "qué "),
        TERMS("primero", "porque", "recomiendo", "importante"),
        TERMS("hola", "gracias", "vale", "sí", "no")
    }
};
#undef TERMS

typedef struct { excerpt_t line[2]; } pair_t;
typedef struct {
    pair_t pending, first, middle, last;
    excerpt_t decisions[2], tasks[2];
    const uint8_t *midpoint;
    unsigned language;
} summary_t;

static bool same(const pair_t *a, const pair_t *b)
{
    return a->line[USER].hash == b->line[USER].hash &&
           a->line[ASSISTANT].hash == b->line[ASSISTANT].hash;
}

static unsigned rank_pair(const pair_t *p)
{
    return p->line[USER].score + p->line[ASSISTANT].score;
}

static size_t distance_from_middle(const pair_t *p, const uint8_t *midpoint)
{
    const uint8_t *pos = p->line[p->line[USER].length ? USER : ASSISTANT].start.p;
    if (!pos) return SIZE_MAX;
    return pos < midpoint ? (size_t)(midpoint - pos) : (size_t)(pos - midpoint);
}

// First and last meaningful exchanges plus the best one in between.
// Keep greetings if they are the only material.
static void close_pair(summary_t *s)
{
    pair_t *p = &s->pending;
    unsigned rank = rank_pair(p);
    if (!rank) return;
    if (rank_pair(&s->first) < 3 && rank >= 3) {
        s->first = *p;
        s->middle = s->last = (pair_t){0};
    } else if (!rank_pair(&s->first)) {
        s->first = *p;
    } else if ((rank >= 3 || rank_pair(&s->first) < 3) &&
               !same(p, &s->first) && !same(p, &s->last)) {
        unsigned previous = rank_pair(&s->last), best = rank_pair(&s->middle);
        if (same(p, &s->middle) || previous > best ||
            (previous == best && distance_from_middle(&s->last, s->midpoint) <
                                 distance_from_middle(&s->middle, s->midpoint)))
            s->middle = s->last;
        s->last = *p;
    }
    *p = (pair_t){0};
}

static void remember(excerpt_t items[2], excerpt_t e)
{
    if (e.hash == items[0].hash || e.hash == items[1].hash) return;
    items[0] = items[1];
    items[1] = e;
}

enum { ANYWHERE, PREFIX, SUFFIX };

static bool matches(const char *text, const char *const *words, int position)
{
    size_t n = strlen(text);
    for (; *words; ++words) {
        if (position != ANYWHERE) {
            size_t m = strlen(*words);
            if (n >= m && !memcmp(position == SUFFIX ? text + n - m : text, *words, m))
                return true;
        } else if (strstr(text, *words)) return true;
    }
    return false;
}

static bool promise(const char *text, size_t n)
{
    // "...ㄹ게요" is a commitment, e.g. "살게요", "연락할게요".
    if (n < 9 || memcmp(text + n - 6, "게요", 6)) return false;
    const uint8_t *p = (const uint8_t *)text + n - 9;
    if ((p[0] & 0xf0) != 0xe0) return false;
    unsigned cp = ((p[0] & 15) << 12) | ((p[1] & 63) << 6) | (p[2] & 63);
    return cp >= 0xac00 && cp <= 0xd7a3 && (cp - 0xac00) % 28 == 8;
}

static void consider(summary_t *s, excerpt_t e, char *line)
{
    if (!e.length) return;
    const note_language_t *lang = &languages[s->language];
    bool user = e.start.role == USER;
    bool question = strchr(line, '?') || strstr(line, "？") || strstr(line, "¿");
    // Normalize only the scratch buffer. Output always reads the original bytes.
    size_t n = e.length;
    while (n && strchr(".!?, ", line[n-1])) line[--n] = '\0';
    while (n >= 3 && (!memcmp(line+n-3, "。", 3) || !memcmp(line+n-3, "！", 3) ||
                      !memcmp(line+n-3, "？", 3))) line[n -= 3] = '\0';
    if (!n) return;
    if (s->language == LANG_EN || s->language == LANG_ES)
        for (size_t i = 0; i < n; ++i)
            if (line[i] >= 'A' && line[i] <= 'Z') line[i] += 'a' - 'A';
    e.hash = 2166136261u;
    for (size_t i = 0; i < n; ++i)
        e.hash = (e.hash ^ (uint8_t)line[i]) * 16777619u;
    e.score = 3 + (n > 24) + (n > 60) + (strpbrk(line, "0123456789") ? 2 : 0);
    if (user && !question && !e.clipped && (s->language != LANG_KO || n >= 9) &&
        !matches(line, lang->uncertain, ANYWHERE)) {
        int position = s->language == LANG_KO || s->language == LANG_JA ? SUFFIX : PREFIX;
        if (matches(line, lang->decisions, position)) {
            remember(s->decisions, e);
            return;
        }
        if ((s->language == LANG_KO && promise(line, n)) || matches(line, lang->tasks, position)) {
            remember(s->tasks, e);
            return;
        }
    }
    if (user ? question || matches(line, lang->questions, ANYWHERE) : matches(line, lang->useful, ANYWHERE))
        e.score += 5;
    for (const char *const *f = lang->filler; *f; ++f)
        if (!strcmp(line, *f)) { e.score = 1; break; }
    excerpt_t *best = &s->pending.line[e.start.role];
    if (e.score > best->score) *best = e;
}

static void scan(summary_t *s, reader_t r)
{
    char text[SENTENCE], bytes[4];
    excerpt_t e = {0};
    bool space = false, ended = false;
    for (;;) {
        reader_t before = r;
        unsigned n = glyph(&r, bytes);
        if (!n) break;
        if (*bytes == ' ') {
            space = e.length != 0;
            continue;
        }
        bool mark = *bytes == '?' || *bytes == '!' ||
                    (n == 3 && (!memcmp(bytes, "？", 3) || !memcmp(bytes, "！", 3) ||
                                !memcmp(bytes, "。", 3)));
        // Keep decimal numbers, versions, URLs and abbreviations together.
        if (e.length && !mark && *bytes != '.' && (ended ||
            (text[e.length - 1] == '.' && (space || n >= 3)))) {
            text[e.length] = '\0';
            consider(s, e, text);
            e = (excerpt_t){0};
            space = ended = false;
        }
        if (!e.length) e.start = before;
        if (e.length + space + n >= sizeof(text)) e.clipped = true;
        if (!e.clipped) {
            if (space) text[e.length++] = ' ';
            memcpy(text + e.length, bytes, n);
            e.length += n;
        }
        space = false;
        ended = mark || (e.clipped && *bytes == '.');
    }
    text[e.length] = '\0';
    consider(s, e, text);
}

static void show_summary(output_t *out, summary_t *s)
{
    const note_language_t *lang = &languages[s->language];
    close_pair(s);
    const pair_t *selected[] = {&s->first, &s->middle, &s->last};
    if (rank_pair(&s->first) >= 3 || (!s->decisions[1].length && !s->tasks[1].length)) {
        for (unsigned i = 0; i < 3; ++i)
            for (unsigned role = 0; role < 2; ++role)
                show(out, lang->role[role], &selected[i]->line[role]);
    }
    for (unsigned i = 0; i < 2; ++i) show(out, lang->decision_label, &s->decisions[i]);
    for (unsigned i = 0; i < 2; ++i) show(out, lang->task_label, &s->tasks[i]);
}

size_t note_text(char *dst, size_t capacity, const uint8_t *data, size_t size,
                 bool full, unsigned language, bool *truncated)
{
    if (truncated) *truncated = size != 0;
    if (!dst || !capacity) return 0;
    dst[0] = '\0';
    if (!size || !data || !valid(data, size)) return 0;
    if (language >= LANG_COUNT) language = LANG_KO;

    const uint8_t *end = data + size;
    const uint8_t *next[2] = {data, data};
    for (unsigned i = 0; i < 2; ++i)
        while (next[i] < end && *next[i] != i) next[i] = after(next[i]);
    output_t out = {dst, 0, capacity, false};
    summary_t summary = {.midpoint = data + size / 2, .language = language};
    while (!out.cut && (next[USER] < end || next[ASSISTANT] < end)) {
        unsigned role = next[USER] < next[ASSISTANT] ? USER : ASSISTANT;
        reader_t r = turn(&next[role], end);
        if (full) {
            emit(&out, languages[language].role[role], r, SIZE_MAX);
        } else {
            if (role == USER) close_pair(&summary);
            scan(&summary, r);
            if (role == ASSISTANT) close_pair(&summary);
        }
    }
    if (!full) show_summary(&out, &summary);
    while (out.used && dst[out.used - 1] == ' ') --out.used;
    dst[out.used] = '\0';
    if (truncated) *truncated = out.cut;
    return out.used;
}
