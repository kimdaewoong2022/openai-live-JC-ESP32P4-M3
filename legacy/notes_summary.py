"""Offline extractive Korean notes for one completed conversation.

Both functions take ordered (speaker, text) pairs. Nothing is sent, printed,
cached across calls or written to disk. All excerpts come from the speakers.
"""
import re
from itertools import chain

_LABELS = {'user': '나', 'ai': 'AI'}
# Strip terminal control sequences and bidi overrides even when text is copied
# out of the plain-text viewer. Preserve Unicode letters and emoji.
_ESCAPE = re.compile(r'(?:\x1b\]|\x9d)[^\x07\x1b\x9c\x9d]*(?:\x07|\x1b\\|\x9c)'
                     r'|(?:\x1b\[|\x9b)[0-?]*[ -/]*[@-~]|\x1b[ -/]*[0-~]')
_CONTROL = re.compile(r'[\x00-\x08\x0b-\x1f\x7f-\x9f\u061c\u200b\u200e\u200f'
                      r'\u202a-\u202e\u2066-\u2069\ud800-\udfff\ufeff]')
_BREAK = re.compile(r"""[?!。！？…]+["'’”」』)]*|\.["'’”」』)]*(?=\s|$)"""
                    r'|(?<=[다요죠음함임네])\.(?=[가-힣])|[\n\u2028\u2029]+')
_FILLER = set('''네 예 응 어 음 아 그래 아하 그렇군요 알겠어 알겠어요 알겠습니다 좋아요 좋습니다
안녕 안녕하세요 반갑습니다 고마워 고마워요 감사합니다 감사해요 천만에요 무엇을도와드릴까요
더궁금한점이있으신가요 좋은질문입니다 좋은질문이에요 맞습니다 그렇습니다 물론입니다 okay ok thanks'''.split())
_OPENER = re.compile(r'^(?:음+ |어+ |아+ |(?:네|예|응|아|좋아요|맞습니다),\s*)')
_QUESTION = re.compile(r'[?？]|어떻게|무엇|어떤|언제|얼마|왜 |뭐|알려|해\s*주|부탁')
_KEY = re.compile(r'핵심|중요|결론|정리하면|먼저|주의|권장|추천|때문|원인|해결|따라서|필요|방법|세요|됩니다')
_DECISION = re.compile(
    r'(?:기로\s*(?:했(?:어요|습니다|다|어)|합시다|해요|하겠습니다|한다|합니다|함)'
    r'|(?:확정|결정)(?:(?:했|됐|되었)(?:어요|습니다|다|어)|합니다|입니다|함|한다)'
    r'|로\s*(?:정했(?:어요|습니다|다|어)|정합시다|정할게요|하죠|할게요|하겠습니다))[.!。… ]*$')
_ACTION = re.compile(
    r'(?:(?:하|사|가|오|쓰|찾|주|읽|보내|맡|올리|받|드리|두|만들|알리)겠습니다|'
    r'(?:해|가|보내|드려|줘|봐|써|마쳐|사|읽어|받아)야\s*(?:해요|합니다|겠어요|겠습니다)'
    r'|할\s*예정입니다|할게|보낼게)[.!。… ]*$')
_UNCERTAIN = re.compile(r'[?？]|예를\s*들|아직|미정|고민|제안|할까요|한다면|했다고|하겠다고|했지만|나요\b|니까\b')
_WORD = re.compile(r'[가-힣]{2,}|[a-zA-Z0-9]{2,}')
_PARTICLE = re.compile(r'(?:에서|으로|은|는|이|가|을|를|에|와|과|의|도)$')


def _clean(text):
    return _CONTROL.sub('', _ESCAPE.sub('', text.replace('\r\n', '\n').replace('\r', '\n'))).strip()


def format_transcript(turns):
    """Return the complete labelled transcript, including short acknowledgments."""
    return '\n\n'.join(f'{_LABELS[role]}\n{text}' for role, raw in turns
                       if (text := _clean(raw)))


def _sentences(text):
    """Bound excerpt size for unpunctuated ASR runs without changing the original."""
    start = 0
    for end in chain((m.end() for m in _BREAK.finditer(text)), [len(text)]):
        whole = end - start <= 160
        while end - start > 160:
            cut = text.rfind(' ', start + 75, start + 158)
            if cut < 0:
                cut = start + 157
            yield text[start:cut].strip() + '…', False
            start = cut
        part = text[start:end].strip()
        if part:
            yield part, whole
        start = end


def _topics(text):
    return {_PARTICLE.sub('', w.lower()) for w in _WORD.findall(text)}


def _promise(key):
    # Korean future commitment ending, e.g. "살게요", "주문할게요".
    return (len(key) > 2 and key.endswith('게요') and '가' <= key[-3] <= '힣'
            and (ord(key[-3]) - ord('가')) % 28 == 8)


def _key(text):
    return ''.join(text.lower().split()).rstrip('.,!?。！？…')


def _remember(items, text):
    key = _key(text)
    if key not in items:
        if len(items) == 5:
            del items[next(iter(items))]
        items[key] = text


def _excerpt(role, text, keywords, decisions, actions):
    """Keep a few scored excerpts per turn, even for very long captions."""
    best = second = None
    for index, (part, whole) in enumerate(_sentences(text)):
        part = _OPENER.sub('', part)
        key = _key(part)
        if not key or key in _FILLER or not any(c.isalnum() for c in key):
            continue
        # Never infer a commitment from the assistant's suggestions.
        if role == 'user' and whole and not _UNCERTAIN.search(part):
            if _DECISION.search(part):
                _remember(decisions, part)
                continue
            if _ACTION.search(part) or _promise(key):
                _remember(actions, part)
                continue
        score = min(3, len(part) // 12) + 2 * bool(re.search(r'\d', part))
        if role == 'user':
            score += 5 * bool(_QUESTION.search(part))
        else:
            score += 3 * bool(_KEY.search(part)) + min(3, len(keywords & _topics(part)))
        point = (index, score, part)
        if best and key == _key(best[2]):
            continue
        if best is None or score > best[1]:
            second = best
            best = point
        elif second is None or score > second[1]:
            second = point
    if best is None:
        return 0, ''
    # Read the two most informative sentences in the original order.
    parts = [best]
    if second and len(best[2]) + len(second[2]) <= 190:
        parts.append(second)
    return best[1], ' '.join(p[2] for p in sorted(parts))


def summarize(turns):
    """Select representative exchanges across the session and explicit user plans."""
    if not hasattr(turns, '__len__'):
        turns = list(turns)
    decisions, actions = {}, {}
    # Retain the best exchange in each of 16 time ranges. Give the first and
    # last meaningful exchanges their own places regardless of score.
    step = max(1, (len(turns) + 15) // 16)
    groups = {}
    # Keep short replies available for an exchange made up entirely of greetings
    # or acknowledgements. They carry meaning in a two-line conversation.
    short = []
    first = last = pending = None
    for index, (role, raw) in enumerate(turns):
        text = _clean(raw)
        if not text:
            continue
        if len(short) < 4:
            preview = ' '.join(text[:121].split())
            if len(text) > 120:
                preview = preview[:120].rstrip() + '…'
            short.append(f'{_LABELS[role]}　{preview}')
        keywords = _topics(pending[2]) if pending and role == 'ai' else set()
        score, snippet = _excerpt(role, text, keywords, decisions, actions)
        if not snippet and role == 'ai' and pending and len(turns) == 2 and len(text) <= 120:
            snippet = text
        if not snippet:
            if role == 'user':
                pending = None
            continue
        content = f'{_LABELS[role]}　{snippet}'
        if role == 'ai' and pending:
            position, question_score, question = pending
            content = f'나　{question}\n   AI　{snippet}'
            score += question_score + 2
            pending = None
        else:
            position = index
            pending = (index, score, snippet) if role == 'user' else None
        item = (position, score, content)
        if first is None or first[0] == position:
            first = item
        last = item
        section = position // step
        if section not in groups or score >= groups[section][1]:
            groups[section] = item
    chosen = {}
    if first:
        chosen = {first[0]: first, last[0]: last}
        middle = [x for x in groups.values() if x[0] not in chosen]
        # Spread the remaining slots through time rather than picking a cluster.
        span = min(len(middle), 6)
        for i in range(span):
            pool = middle[i * len(middle) // span:(i + 1) * len(middle) // span]
            item = max(pool, key=lambda x: x[1])
            chosen[item[0]] = item
    highlights = {}
    for _, _, text in sorted(chosen.values()):
        highlights.setdefault(_key(text), text)
    sections = [('주요 대화', highlights), ('결정한 내용', decisions), ('할 일', actions)]
    notes = [title + '\n' + '\n'.join('• ' + text for text in items.values())
             for title, items in sections if items]
    if notes:
        return '\n\n'.join(notes)
    if short:
        return '주요 대화\n' + '\n'.join('• ' + line for line in short)
    return '출력할 대화가 없습니다.'
