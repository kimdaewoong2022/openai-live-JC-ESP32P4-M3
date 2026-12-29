"""Passively sample a user-started P4 call, or analyze a saved PERF log.

Leave the board at Home for ~10 seconds before starting the call. This tool
only polls numeric diagnostics. The board controls when audio starts/stops.
"""
import argparse
import re
import sys
import time
from pathlib import Path

FIELDS = ('us idle_a idle_b ui on busy live standby frames skip render tx rx played '
          'drops waits rebuff target source shown user ai paint lcd touch').split()
STAMP = re.compile(r'^[0-9]{2}:[0-9]{2}:[0-9]{2} ')
HEALTH = ('ps losses wifi_reason dma_empty rebuff waits gap_ms late missing full '
          'reordered udp_errors udp_errno fail_line flags age_ms poll_us slow '
          'rx_us send_us extra recovered tx_drop rx_drop send_err test').split()
END = re.compile(
    r'P4 LIVE end=(stop|closed|idle|offline|auth|forbidden|limit|model|api|audio|mic|'
    r'speaker|opus|encode|decode|timeout|disconnected|channel|peer|offer|answer|http|'
    r'unfinalized) finalized=([01]) tx=([0-9]+) rx=([0-9]+) played=([0-9]+) dropped=([0-9]+)')


def parse(line):
    """Return only known numeric fields. Never echo unrecognized USB text."""
    if not line.startswith('P4 PERF '):
        return None
    data = {}
    for token in line[8:].split():
        name, _, value = token.partition('=')
        if name not in FIELDS and name != 'page':
            continue
        if name in data or not re.fullmatch('[0-9]{1,20}', value):
            return None
        data[name] = int(value)
    if all(k in data for k in FIELDS):
        return data
    return None


def health_counters(line):
    # Version 1.3 emits a final, numeric-only snapshot just before LIVE end.
    if not line.startswith('P4 HEALTH '):
        return None
    values = {}
    for token in line.split()[2:]:
        k, _, v = token.partition('=')
        if (k not in HEALTH and k != 'repair') or k in values or not re.fullmatch(r'-?[0-9]{1,20}', v):
            return None
        values[k] = int(v)
    return values if all(k in values for k in HEALTH) else None


def observe(port):
    start = send = last_valid = time.monotonic()
    busy = False
    got_end = False
    drain_until = None
    while time.monotonic() - start < 300:
        now = time.monotonic()
        if drain_until is not None:
            if got_end or now >= drain_until:
                return
        elif now >= send:
            port.write(b'\nPERF\n')
            send += 1.5
            if send <= now:
                send = now + 1.5
        if now - last_valid > 12:
            raise RuntimeError('No valid PERF response for 12 s. Check USB and firmware.')
        line = port.readline(768).decode('ascii', 'replace').strip()
        stamp = time.strftime('%H:%M:%S')
        data = parse(line)
        if data:
            last_valid = time.monotonic()
            print(stamp, 'P4 PERF', *(f'{k}={v}' for k, v in data.items()), flush=True)
            yield data
            if busy and not data['busy']:
                # The SDK can go idle just before the controller emits LIVE end.
                # Drain that last line, without sending any further commands.
                drain_until = time.monotonic() + 0.6
            busy |= bool(data['busy'])
        elif busy and (counters := health_counters(line)):
            print(stamp, 'P4 HEALTH', *(f'{k}={v}' for k, v in counters.items()), flush=True)
        elif busy and (end := END.fullmatch(line)):
            got_end = True
            print(stamp, 'P4 LIVE end=%s finalized=%s tx=%s rx=%s played=%s dropped=%s'
                  % end.groups(), flush=True)
    print('Sampling timed out after 300 s. Board state unchanged.', file=sys.stderr)


def mode(s):
    if s['on'] == s['lcd'] == 1 and not s['standby']:
        if s['busy'] == s['live'] == 1:
            return 'live'
        if not s['busy'] and not s['live'] and s.get('page', 0) == 0:
            return 'home'
    return None


def interval(a, b):
    dt = b['us'] - a['us']
    # FreeRTOS uses a 32-bit microsecond timer. Its context-switch accounting
    # loses part of a slice on timer wrap. Reject crossings, resets and gaps.
    if not 0 < dt <= 2_500_000 or a['us'] >> 32 != b['us'] >> 32:
        return None
    cpu = [(b[k] - a[k]) & 0xffffffff for k in ('idle_a', 'idle_b', 'ui')]
    # The running task's last time slice is charged only at switch-out.
    if max(cpu) > dt + 20_000:
        return None
    if any(b[k] < a[k] for k in ('frames', 'skip', 'render')):
        return None
    return dict(dt=dt, core0=dt-cpu[0], core1=dt-cpu[1], ui=cpu[2],
                frames=b['frames']-a['frames'], skip=b['skip']-a['skip'],
                render=b['render']-a['render'])


def summarize(data):
    groups = {'home': [], 'live': []}
    called = False
    for a, b in zip(data, data[1:]):
        called |= bool(a['busy'] or b['busy'])
        key = mode(a)
        if not key or key != mode(b) or (key == 'home' and called):
            continue
        row = interval(a, b)
        if row and (key != 'home' or 'page' in a or row['frames']):
            groups[key].append(row)
    for key, rows in groups.items():
        if not rows:
            print(f'SUMMARY {key} intervals=0')
            continue
        total = {k: sum(r[k] for r in rows) for k in rows[0]}
        dt = total['dt']
        # Core usage excludes idle. UI usage is a fraction of ONE core.
        # render_pct is elapsed time, not additional CPU usage.
        peaks = [50*(r['core0']+r['core1'])/r['dt'] for r in rows
                 if 1_200_000 <= r['dt'] <= 1_800_000]
        print(f"SUMMARY {key} intervals={len(rows)} seconds={dt/1e6:.3f} "
              f"core0_pct={100*total['core0']/dt:.3f} core1_pct={100*total['core1']/dt:.3f} "
              f"chip_pct={50*(total['core0']+total['core1'])/dt:.3f} "
              f"peak_chip_1p5s_pct={max(peaks, default=float('nan')):.3f} "
              f"ui_pct={100*total['ui']/dt:.3f} render_pct={100*total['render']/dt:.3f} "
              f"fps={1e6*total['frames']/dt:.2f} frames={total['frames']} skip={total['skip']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--analyze', type=Path, metavar='FILE',
                        help='Analyze an existing log without opening USB')
    args = parser.parse_args()
    if args.analyze:
        with args.analyze.open(encoding='utf-8', errors='replace') as log:
            data = [s for line in log if (s := parse(STAMP.sub('', line.strip())))]
    else:
        import control
        with control.open_port() as port:
            data = list(observe(port))
    if not data:
        raise RuntimeError('No valid PERF samples.')
    summarize(data)


if __name__ == '__main__':
    try:
        main()
    except (RuntimeError, OSError, KeyboardInterrupt) as exc:
        sys.exit(str(exc) or 'Interrupted')
