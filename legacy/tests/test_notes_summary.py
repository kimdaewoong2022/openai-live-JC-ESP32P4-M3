"""Synthetic-only local checks. Run with python -B -m unittest discover -s tests."""
from contextlib import redirect_stdout
import io
from pathlib import Path
import re
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from notes_summary import format_transcript, summarize


class NotesTests(unittest.TestCase):
    def test_korean_answer_and_followup(self):
        turns = [
            ('user', '음 안녕하세요! 바질을 키우려고 하는데요. 물은 얼마나 자주 줘야 하나요?'),
            ('ai', '안녕하세요. 처음에는 다소 어렵게 느껴질 수도 있습니다. '
                   '겉흙이 마르면 물을 주세요. 과습에 주의해야 합니다.'),
            ('user', '바질로 결정했어요. 내일 씨앗을 사겠습니다.'),
            ('ai', '네, 좋습니다.'),
        ]
        self.assertEqual(summarize(turns),
                         '주요 대화\n• 나　바질을 키우려고 하는데요. 물은 얼마나 자주 줘야 하나요?\n'
                         '   AI　겉흙이 마르면 물을 주세요. 과습에 주의해야 합니다.\n\n'
                         '결정한 내용\n• 바질로 결정했어요.\n\n할 일\n• 내일 씨앗을 사겠습니다.')
        full = format_transcript(turns)
        self.assertIn('나\n음 안녕하세요!', full)
        self.assertTrue(full.endswith('AI\n네, 좋습니다.'))
        self.assertLess(len(summarize(turns)), len(full))

    def test_no_inferred_dates_or_plans(self):
        s = summarize([('user', '버전 3.14로 확정됐나요?'),
                       ('ai', '내일 다시 논의하기로 했어요. 제가 보내겠습니다.'),
                       ('user', '아직 결정하지 않았어요. 3.14는 후보예요.')])
        self.assertNotIn('결정한 내용', s)
        self.assertNotIn('할 일', s)
        self.assertEqual(set(re.findall(r'\d+(?:\.\d+)?', s)), {'3.14'})

    def test_future_decision_is_a_task(self):
        s = summarize([('user', '마감은 금요일로 정했는데 바뀌었어요. 날짜는 내일 확정할게요.')])
        self.assertNotIn('결정한 내용', s)
        self.assertIn('할 일\n• 날짜는 내일 확정할게요.', s)

    def test_deduplication_and_labels(self):
        pair = [('user', '바질은 언제 심나요?'), ('ai', '따뜻한 봄에 심으세요.')]
        s = summarize(pair * 10 + [('user', '내일 씨앗을 살게요. 내일 씨앗을 살게요.')])
        self.assertEqual(s.count('바질은'), 1)
        self.assertEqual(s.count('심으세요'), 1)
        self.assertEqual(s.count('씨앗을 살게요'), 1)
        self.assertIn('할 일\n• 내일', s)
        self.assertEqual(format_transcript(pair * 10).count('심으세요'), 10)

    def test_short_unfinished_questions(self):
        self.assertEqual(summarize([('user','서울역까지 얼마나 걸려요?')]),
                         '주요 대화\n• 나　서울역까지 얼마나 걸려요?')
        self.assertEqual(summarize([('ai','버스는 15분마다 출발해요.')]),
                         '주요 대화\n• AI　버스는 15분마다 출발해요.')
        self.assertEqual(format_transcript([]), '')
        self.assertEqual(summarize([('user','  '), ('ai','좋습니다!')]),
                         '주요 대화\n• AI　좋습니다!')

    def test_greeting_only_and_short_replies(self):
        self.assertEqual(summarize([('user', '안녕하세요!'), ('ai', '반갑습니다.')]),
                         '주요 대화\n• 나　안녕하세요!\n• AI　반갑습니다.')
        self.assertIn('AI　네.', summarize([('user', '잘 들리나요?'), ('ai', '네.')]))
        self.assertLessEqual(summarize([('user', '네.')] * 256).count('• '), 4)
        self.assertEqual(summarize([]), '출력할 대화가 없습니다.')

    def test_sanitized_output(self):
        text = '\x1b[31m한글\x1b[0m\x1b]0;hidden\x07\r\n\u202e🙂\x00'
        with redirect_stdout(io.StringIO()) as output:
            self.assertEqual(format_transcript([('user', text)]), '나\n한글\n🙂')
            self.assertNotRegex(summarize([('user', text)]), r'[\x00\x1b\u202e]|hidden')
            self.assertEqual(format_transcript([('ai', '\x9d' * 65536 + '전달')]), 'AI\n전달')
            self.assertNotIn('한글', summarize([('user','다른 주제로 넘어갈까요?')]))
        self.assertFalse(output.getvalue())

    def test_long_conversation(self):
        turns = []
        for i in range(1024):
            turns += [('user', f'질문 {i}의 준비물은 무엇인가요?'),
                      ('ai', f'준비물 {i}을 가져오세요.')]
        summary = summarize(turns)
        self.assertIn('준비물 0을', summary)
        self.assertIn('준비물 1023을', summary)
        topics = list(map(int, re.findall(r'준비물 (\d+)을', summary)))
        self.assertTrue(any(350 < t < 680 for t in topics))
        self.assertEqual(topics, sorted(topics))
        self.assertLessEqual(len(topics), 8)
        self.assertEqual(format_transcript(turns).count('가져오세요.'), 1024)

    def test_large_unpunctuated_turn_and_final_question(self):
        text = '반복 ' * 150000
        self.assertGreater(len(text.encode()), 1024 * 1024)
        turns = [('user', text), ('ai', '요약을 준비했습니다.'), ('user', '마지막 질문입니다.')]
        summary = summarize(turns)
        self.assertLess(len(summary), 600)
        self.assertIn('마지막 질문입니다.', summary)
        self.assertIn(text.rstrip(), format_transcript(turns))


if __name__ == '__main__':
    unittest.main()
