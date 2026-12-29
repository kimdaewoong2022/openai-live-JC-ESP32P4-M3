"""Check JC-P4 WebRTC lifecycle and silent Opus playout on-device without an API call.
The same decoder, playback thread and speaker DMA are used for every profile.
No microphone PCM is read. No user audio or remote endpoint is involved.
"""
import re
import sys
import time

import serial
from control import fields, open_port, request
from device import need


def numeric_line(port, tag, timeout):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        line = port.readline(768).decode('ascii', 'replace').strip()
        if line.startswith(('Guru Meditation', 'ESP-ROM:', 'abort()', 'assert failed:')):
            raise RuntimeError('Unexpected board reset')
        if re.fullmatch(r'P4 ' + tag + r'(?: [a-z_]+=-?\d+)+', line):
            print(line, flush=True)
            return fields(line)
    raise RuntimeError('No ' + tag + ' counters')


def health(port):
    port.write(b'\nHEALTH\n')
    return numeric_line(port, 'HEALTH', 4)


def idle(port):
    state = request(port, b'STATUS', timeout=6, quiet=True)
    need(state.get('page') == 0 and state.get('busy') == 0 and state.get('lcd') == 1
         and state.get('touch') == 1, 'Keep the board idle at Home')
    return state


def main():
    with open_port() as port:
        first = idle(port)
        before = health(port)
        request(port, b'PEER', timeout=20, quiet=True)
        print('PASS WebRTC local lifecycle x5', flush=True)
        samples = {}
        for mode, hold, target in [('BASE', 200, 120), ('80', 80, 300),
                                   ('200', 200, 300), ('480', 480, 300),
                                   ('GAP', 0, 300), ('REPAIR', 0, 300)]:
            need(idle(port)['taps'] == first['taps'], 'Touch detected, stopping tests')
            gap = mode in ('GAP','REPAIR')
            print(f'Offline profile={mode} hold_ms={hold} target_ms={target} '
                  f'omitted={25 if gap else 0}', flush=True)
            request(port, b'PLAYTEST ' + mode.encode(), timeout=5, quiet=True)
            counters = numeric_line(port, 'PLAYTEST', 20)
            need(counters['target'] == target and counters['ok'] == 1 and
                 counters['rx'] == (275 if gap else 300) and
                 counters['repair'] == (25 if mode == 'REPAIR' else 0) and
                 counters['played'] == (132000 if mode == 'GAP' else 144000) and
                 not counters['dropped'], 'Local playback failed on ' + mode)
            samples[mode] = counters
        after = health(port)
        end = idle(port)
        print(f"HOME ready={end['ready']} busy={end['busy']} heap={end['heap']} lcd={end['lcd']} touch={end['touch']}")
        need(not after['test'] and after['losses'] == before['losses'], 'Review Wi-Fi or test state')
        need(samples['BASE']['dma'] > 0 and samples['BASE']['rebuff'] > 0,
             'Baseline did not exercise a real TX underrun')
        need(samples['GAP']['dma'] and samples['GAP']['rebuff'],
             'Uncorrected packet loss did not exercise the output starvation path')
        for mode in ('80', '200', 'REPAIR'):
            need(not samples[mode]['dma'] and not samples[mode]['rebuff'],
                 'Unexpected underrun on ' + mode)
        need(samples['480']['dma'] and samples['480']['rebuff'],
             'Severe test did not exercise the recovery path')
        print('PASS silent Opus playout, DMA, deliberate stall, loss and recovery')


if __name__ == '__main__':
    try:
        main()
    except (RuntimeError, serial.SerialException, KeyboardInterrupt) as exc:
        sys.exit(str(exc) or 'Interrupted')
