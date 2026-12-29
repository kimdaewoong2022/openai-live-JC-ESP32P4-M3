"""Measure the running P4 UI task, without requesting a voice session."""
import argparse
import sys
import time
import serial
from control import open_port, request, fields
from device import need

def stats(port):
    port.write(b'\nMOTION\n')
    deadline = time.monotonic() + 4
    while time.monotonic() < deadline:
        line = port.readline(480).decode('ascii', 'replace').strip()
        if line.startswith('P4 MOTION on='):
            return fields(line)
    raise RuntimeError('No motion counters. Check the running firmware version.')

def check_home(port):
    state=request(port,b'STATUS',timeout=5,quiet=True)
    need(state.get('lcd') and state.get('touch') and state.get('page') == 0 and
         not state.get('busy'), '보드를 홈 화면에 둔 상태에서만 비교할 수 있습니다.')
    return state

def sample(port, seconds, home):
    before = check_home(port) if home else request(port, b'STATUS',quiet=True)
    a=stats(port)
    time.sleep(seconds)
    b=stats(port)
    after = request(port,b'STATUS',quiet=True)
    need(a['on']==b['on'] and b['clock_us']>a['clock_us'] and b['drawn']>=a['drawn'],
         'Board or setting changed during the test')
    if home:
        need(before['taps']==after['taps'] and after['page']==0 and not after['busy'],
             '화면 조작이 감지되어 측정을 중단했습니다.')
    elapsed=b['clock_us']-a['clock_us']
    frames=b['drawn']-a['drawn']
    skipped=b['skipped']-a['skipped']
    cost=b['elapsed_us']-a['elapsed_us']
    cpu=(b['task_us']-a['task_us']) & 0xffffffff
    need(cpu<=elapsed*1.05, 'Task clock discontinuity')
    print('P4 SAMPLE on=%d page=%d busy=%d ms=%d frames=%d fps=%.2f skipped=%d '
          'task_pct=%.3f motion_pct=%.3f mean_us=%d cache_bytes=%d free_internal=%d' %
          (a['on'],before['page'],before['busy'],elapsed//1000,frames,frames*1000000/elapsed,
           skipped,cpu*100/elapsed,cost*100/elapsed,cost//max(1,frames+skipped),
           b['cache'],after['heap']), flush=True)
    return cpu*100/elapsed,frames

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compare',action='store_true',help='Briefly switch motion off and on while idle at Home')
    parser.add_argument('--seconds',type=int,default=10)
    args=parser.parse_args()
    need(2<=args.seconds<=60, 'Measure for 2–60 seconds')
    with open_port() as port:
        if not args.compare:
            sample(port,args.seconds,False)
            return
        check_home(port)
        prior=stats(port)['on']
        need(prior, '설정 화면에서 애니메이션을 켠 상태에서만 비교합니다.')
        def toggle(value):
            check_home(port)
            request(port,b'MOTION '+str(value).encode(),timeout=3,quiet=True)
            time.sleep(0.5)
            need(stats(port)['on']==value,'Animation switch did not change')
        try:
            toggle(0)
            off,frozen=sample(port,args.seconds,True)
            need(not frozen,'Unexpected frames while disabled')
            toggle(1)
            on,frames=sample(port,args.seconds,True)
            need(frames>0,'No frames rendered')
            print('P4 DELTA one_core_pct_points=%.3f' % (on-off), flush=True)
        finally:
            if stats(port)['on']!=prior:
                toggle(prior)
            request(port,b'STATUS')

if __name__=='__main__':
    try:
        main()
    except (RuntimeError, serial.SerialException, KeyboardInterrupt) as e:
        sys.exit(str(e) or 'Interrupted')
