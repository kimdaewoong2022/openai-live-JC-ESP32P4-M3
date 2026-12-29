"""Host-side protocol regression tests. Only synthetic records, no hardware."""
import io
import unittest
import zlib
from unittest.mock import patch

from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import notes_receiver as rx


def record(role, text, start=0, end=0):
    payload = text.encode("utf-8")
    return rx.HEADER.pack(role, start, end, len(payload)) + payload


class TestNotesReceiver(unittest.TestCase):
    def setUp(self):
        self.port = io.BytesIO()
        self.events = []
        self.reader = rx.Receiver(self.port, self.events.append)
        self.reader.line(self.reader.ready, 1)
        self.token = "abcd0001"
        self.nonce = self.reader.nonce
        self.raw = record(0, "내일") + record(0, " 만날까요?") + record(1, "좋아요.")

    def send(self, data, offset=0, *, nonce=None, token=None, total=None, crc=None,
             partial=0, duration=30):
        if total is None:
            total = len(self.raw)
        if crc is None:
            crc = zlib.crc32(data)
        line = (f"P4 NOTE {nonce or self.nonce} {token or self.token} {total} {duration} "
                f"{partial} {offset} {crc:08x} {data.hex()}").encode()
        self.reader.line(line, 2)

    def notes(self):
        return [e for e in self.events if e["event"] == "notes"]

    def test_reassembly_and_ui_confirmation(self):
        self.send(self.raw[:14])
        self.send(self.raw[:14])   # Lost ACK, split a Korean code point.
        self.send(self.raw[14:], 14)
        self.send(self.raw[14:], 14)
        self.assertEqual(len(self.notes()), 1)
        event = self.notes()[0]
        self.assertEqual(event["turns"], 2)
        self.assertIn("내일 만날까요?", event["transcript"])
        self.assertIn("만날까요?", event["summary"])
        self.assertFalse(self.reader.accepted("0" * 24))
        self.assertNotIn(b"NOTES OK", self.port.getvalue())
        self.assertTrue(self.reader.accepted(event["id"]))
        self.assertFalse(self.reader.accepted(event["id"]))
        self.assertEqual(self.port.getvalue().count(b"NOTES OK"), 1)
        self.assertEqual(self.port.getvalue().count(b"NOTES ACK"), 4)
        self.assertFalse(self.reader.raw)

    def test_unrelated_lines_corruption_and_retries(self):
        self.reader.line(b"P4 LIVE end=idle", 1)
        self.send(self.raw, nonce="0" * 16)
        self.send(self.raw, crc=0)
        self.send(self.raw[12:], 12)
        self.assertFalse(self.port.getvalue())
        self.send(self.raw, partial=1)
        self.assertTrue(self.notes()[0]["partial"])
        self.reader.expire(18)
        self.assertIn(b"NOTES FAIL", self.port.getvalue())
        self.assertFalse(self.reader.raw)

    def test_reject_metadata_gaps_and_bad_records(self):
        self.send(self.raw, total=rx.LIMIT + 1)
        self.send(self.raw[:4])
        self.send(self.raw[7:], 7)
        self.send(self.raw[:4])
        self.send(self.raw[4:], 4, duration=31)
        self.send(self.raw[:4])
        self.send(b"abcd")
        for bad in [b"short", record(2, "bad"), record(1, "가")[:-1],
                    record(0, "a")[:-1] + b"\xff", record(0, "   ")]:
            self.send(bad, total=len(bad))
        self.assertEqual(self.port.getvalue().count(b"NOTES FAIL"), 9)
        self.assertFalse(self.notes())

    def test_retry_never_mixes_archives(self):
        self.send(self.raw[:18])
        payload = record(1, "두 번째 대화입니다.")
        self.send(payload, token="12345678", total=len(payload))
        self.assertEqual(self.notes()[0]["turns"], 1)
        self.assertNotIn("내일", self.notes()[0]["transcript"])

    def test_timing_and_interleaved_deltas(self):
        raw = (record(0, "이번 ", 100, 300) + record(1, "네.", 500, 600) +
               record(0, "주말에", 400, 450) + record(0, "다음 질문", 2500, 2700))
        self.assertEqual(rx.decode_turns(raw),
                         [("user", "이번 주말에"), ("ai", "네."), ("user", "다음 질문")])
        self.assertEqual(len(rx.decode_turns((record(0, "안녕") + record(1, "네")) * 101)), 202)

    def test_split_ack_from_app(self):
        self.send(self.raw)
        pipe = rx.AppPipe()
        with patch("select.select", return_value=([0], [], [])), \
             patch("os.read", side_effect=[b"OK " + self.nonce.encode(),
                                           self.token.encode() + b"\n", b""]):
            pipe.poll(self.reader)
            self.assertTrue(self.reader.pending)
            pipe.poll(self.reader)
            self.assertFalse(self.reader.pending)
            pipe.poll(self.reader)
            self.assertFalse(pipe.running)

    def test_idle_receiver_only_sends_ping_and_bye(self):
        class Port(io.BytesIO):
            is_open = True
            in_waiting = 0

        port = Port()
        with patch("select.select", return_value=([0], [], [])), patch("os.read", return_value=b""):
            rx.serve(port, rx.AppPipe())
        self.assertRegex(port.getvalue(), rb"^\nNOTES PING [0-9a-f]{16}\n$")


if __name__ == "__main__":
    unittest.main()
