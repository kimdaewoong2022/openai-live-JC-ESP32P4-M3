"""USB worker for 대화 수신기.app. Never request or log a conversation."""
import argparse
import json
import os
import re
import secrets
import select
import signal
import struct
import sys
import time
import zlib

import serial
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from control import open_port, request
from notes_summary import format_transcript, summarize

LIMIT = 2 * 1024 * 1024
HEADER = struct.Struct("<BIII")
PACKET = re.compile(
    rb"P4 NOTE ([0-9a-f]{16}) ([0-9a-f]{8}) ([0-9]{1,7}) ([0-9]{1,10}) "
    rb"([01]) ([0-9]{1,7}) ([0-9a-f]{8}) ([0-9a-f]{2,1024})"
)


def decode_turns(raw):
    """Use the subtitle time window, without the screen's rolling history limit."""
    position = 0
    blocks = []
    last = {}
    while position < len(raw):
        if len(raw) - position < HEADER.size:
            raise ValueError("short header")
        role, start, end, count = HEADER.unpack_from(raw, position)
        position += HEADER.size
        if role > 1 or not count or position + count > len(raw):
            raise ValueError("invalid record")
        text = raw[position:position + count].decode("utf-8")
        position += count
        previous = last.get(role)
        if previous is None or not previous[1] <= start <= previous[2] + 1500 or (
                not start and not end and previous is not blocks[-1]):
            previous = ["ai" if role else "user", start, end, []]
            blocks.append(previous)
            last[role] = previous
        previous[2] = max(previous[2], end)
        previous[3].append(text)
    return [(role, "".join(parts)) for role, _, _, parts in blocks]


def report(nonce, token, raw, duration, partial):
    turns = decode_turns(raw)
    transcript = format_transcript(turns)
    if not transcript:
        raise ValueError("empty transcript")
    return dict(event="notes", id=nonce + token, duration=duration, partial=partial,
                turns=len(turns), transcript=transcript, summary=summarize(turns))


class Receiver:
    """One transfer per physical tap. Only acknowledge delivery after the UI accepts."""
    def __init__(self, port, emit):
        self.port = port
        self.emit = emit
        self.nonce = secrets.token_hex(8)
        self.ready = ("P4 NOTES READY " + self.nonce).encode()
        self.last_seen = 0
        self.token = None
        self.raw = bytearray()
        self.frames = 0
        self.pending = False
        self.last_progress = -1
        self.error_until = 0

    def command(self, op, *args):
        data = ("\nNOTES " + " ".join((op, self.nonce, *map(str, args))) + "\n").encode()
        if self.port.write(data) != len(data):
            raise serial.SerialException("short USB write")

    def clear(self):
        self.raw.clear()
        self.pending = False
        self.token = None
        self.last_progress = -1

    def fail(self, now):
        self.command("FAIL", self.token)
        self.clear()
        self.error_until = now + 3
        self.emit(dict(event="status", state="error"))

    def accepted(self, identifier):
        if self.pending and identifier == self.nonce + self.token:
            self.command("OK", self.token)
            self.clear()
            self.emit(dict(event="status", state="connected"))
            return True
        return False

    def expire(self, now):
        if self.token and now - self.updated > (15 if self.pending else 4):
            self.fail(now)

    def line(self, line, now):
        if line == self.ready:
            self.last_seen = now
            if not self.token and now >= self.error_until:
                self.emit(dict(event="status", state="connected"))
            return
        match = PACKET.fullmatch(line)
        if not match or not self.last_seen or match[1].decode() != self.nonce:
            return
        token = match[2].decode()
        total, duration, partial, offset = map(int, match.groups()[2:6])
        try:
            data = bytes.fromhex(match[8].decode())
        except ValueError:
            return  # Bad frames are retried by the sender.
        if zlib.crc32(data) != int(match[7], 16):
            return
        if token != self.token:
            if offset:
                return
            self.clear()
            self.token = token
            self.meta = (total, duration, partial)
            self.frames = 0
        end = offset + len(data)
        if (self.meta != (total, duration, partial) or not 0 < total <= LIMIT or
                end > total or offset > len(self.raw)):
            self.fail(now)
            return
        if offset < len(self.raw):
            if self.raw[offset:end] != data or end != len(self.raw):
                self.fail(now)
                return
            self.command("ACK", token, end)
            return
        self.raw.extend(data)
        self.frames += 1
        self.updated = self.last_seen = now
        self.command("ACK", token, end)
        progress = end * 100 // total
        if progress != self.last_progress:
            self.emit(dict(event="status", state="receiving", progress=end / total))
            self.last_progress = progress
        if end == total:
            try:
                event = report(self.nonce, token, self.raw, duration, bool(partial))
            except ValueError:
                self.fail(now)
                return
            self.pending = True
            self.emit(event)


def lines(port, pending):
    """Cap unrelated boot/diagnostic lines. Never forward them to the app."""
    pending.extend(port.read(min(4096, port.in_waiting or 1)))
    while b"\n" in pending:
        end = pending.index(10)
        yield bytes(pending[:end]).rstrip(b"\r")
        del pending[:end + 1]
    if len(pending) > 2048:
        pending.clear()


def verify_fixture(event):
    question = "주말에 산책하려면 무엇을 준비할까요?"
    answer = "편한 신발과 물을 챙기고 출발 전에 날씨를 확인하세요."
    if (event["turns"] != 10 or event["duration"] != 32 or event["partial"] or
            event["transcript"] != format_transcript([("user", question), ("ai", answer)] * 5)
            or question not in event["summary"] or answer not in event["summary"]):
        raise ValueError("unexpected check fixture")


def check():
    # A distinct fixed sample, only from an idle HOME page with no archive.
    results = []
    with open_port() as port:
        info = request(port, b"STATUS", timeout=4, quiet=True)
        if (info.get("page"), info.get("busy")) != (0, 0):
            raise RuntimeError("HOME required")
        port.timeout = 0.08
        receiver = Receiver(port, lambda e: results.append(e) if e["event"] == "notes" else None)
        pending = bytearray()
        started = False
        deadline = time.monotonic() + 10
        ping = 0
        try:
            while time.monotonic() < deadline:
                if time.monotonic() >= ping:
                    receiver.command("PING")
                    ping = time.monotonic() + 1
                for line in lines(port, pending):
                    receiver.line(line, time.monotonic())
                if receiver.last_seen and not started:
                    receiver.command("CHECK")
                    started = True
                if results:
                    verify_fixture(results[0])
                    count = len(receiver.raw)
                    if not receiver.accepted(results[0]["id"]):
                        raise RuntimeError("delivery failed")
                    info = request(port, b"STATUS", timeout=4, quiet=True)
                    print(f"PASS USB2 sample: {count} bytes, {receiver.frames} CRC32 frames, "
                          f"10 Korean turns, 32s, summary + full transcript, ACK/OK, busy={info['busy']}")
                    return
            raise RuntimeError("timeout")
        finally:
            receiver.command("BYE")


class AppPipe:
    """Bounded line-oriented stdin for the Swift view model's delivery receipts."""
    def __init__(self):
        self.buffer = bytearray()
        self.status = None
        self.running = True

    def stop(self, *_):
        self.running = False

    def emit(self, event):
        if event["event"] == "status":
            if event == self.status:
                return
            self.status = event
        data = json.dumps(event, ensure_ascii=False, separators=(",", ":")) + "\n"
        sys.stdout.buffer.write(data.encode("utf-8"))
        sys.stdout.buffer.flush()

    def poll(self, receiver=None, delay=0):
        if not select.select([0], [], [], delay)[0]:
            return
        data = os.read(0, 256)
        if not data:
            self.stop()
            return
        self.buffer.extend(data)
        while b"\n" in self.buffer:
            end = self.buffer.index(10)
            line = bytes(self.buffer[:end])
            del self.buffer[:end + 1]
            if receiver and re.fullmatch(rb"OK [0-9a-f]{24}", line):
                receiver.accepted(line[3:].decode())
        if len(self.buffer) > 256:
            self.buffer.clear()


def serve(port, app):
    port.timeout = 0.06
    port.write_timeout = 1
    receiver = Receiver(port, app.emit)
    pending = bytearray()
    ping = 0
    opened = time.monotonic()
    try:
        while app.running:
            now = time.monotonic()
            if now >= ping:
                receiver.command("PING")
                ping = now + 1
            for line in lines(port, pending):
                receiver.line(line, time.monotonic())
            app.poll(receiver)
            now = time.monotonic()
            receiver.expire(now)
            if now - (receiver.last_seen or opened) > 4:
                app.emit(dict(event="status", state="offline"))
                return
    finally:
        receiver.clear()
        if receiver.last_seen and port.is_open:
            receiver.command("BYE")


def worker():
    app = AppPipe()
    signal.signal(signal.SIGTERM, app.stop)
    app.emit(dict(event="status", state="waiting"))
    while app.running:
        opened = False
        try:
            with open_port() as port:
                opened = True
                serve(port, app)
        except BrokenPipeError:
            return
        except RuntimeError:  # No USB device matching this board.
            app.emit(dict(event="status", state="waiting"))
        except (OSError, serial.SerialException):
            app.emit(dict(event="status", state="offline" if opened else "busy"))
        if app.running:
            app.poll(delay=1)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--stdio", action="store_true", help="private pipe to the Mac app")
    mode.add_argument("--check", action="store_true", help="fixed sample from an idle board")
    args = parser.parse_args()
    if args.check:
        check()
    else:
        worker()
