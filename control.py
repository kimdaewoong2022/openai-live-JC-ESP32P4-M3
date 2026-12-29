"""USB controls for the matched P4. Never take secrets through command-line arguments."""
import argparse
import getpass
import re
import sys
import time
import warnings

import serial
from device import identify, need


def open_port():
    port = serial.Serial(port=None, baudrate=115200, timeout=0.2, write_timeout=4, exclusive=True)
    # macOS asserts both lines at open. Driving them low sequentially can
    # reset the P4 when the native USB interface is reopened.
    port.dtr = True
    port.rts = True
    port.port = identify()
    port.open()
    port.reset_input_buffer()
    return port


def fields(line):
    return {k: int(v) for k,v in re.findall(r'\b([a-z_]+)=(-?\d+)\b',line)}


def request(port, command, *, timeout=25, quiet=False):
    op = command.split(b' ',1)[0].decode('ascii')
    payload = b'\n' + command + b'\n'
    need(port.write(payload) == len(payload), 'USB 전송 실패')
    until = time.monotonic()+timeout
    while time.monotonic() < until:
        s = port.readline(768).decode('ascii','replace').strip()
        if op == "STATUS" and s.startswith("ESP-ROM:"):
            if not quiet:
                print("USB boot detected, waiting for initialization.", flush=True)
            continue
        if s.startswith(('Guru Meditation', 'assert failed:', 'abort()', 'ESP-ROM:')):
            raise RuntimeError('보드가 재부팅되었습니다. 부팅 후 다시 시도하세요.')
        if not s.startswith(('P4 STATUS ', 'P4 TEST ', 'P4 RESULT ', 'P4 SCAN ', 'P4 LIVE ')):
            continue
        if not quiet:
            print(s, flush=True)
        if op=='STATUS' and s.startswith('P4 STATUS version=1 '):
            return fields(s)
        if s.startswith('P4 RESULT cmd='):
            if s.startswith('P4 RESULT cmd=BUSY '):
                raise RuntimeError('대화가 진행 중입니다. 먼저 종료하세요.')
            if s.startswith('P4 RESULT cmd='+op+' '):
                result = fields(s)
                need(result.get('ok')==1, f'{op} 실패 (오류 {result.get("err")})')
                return result
    raise RuntimeError(f'{op} 응답 시간 초과')


def setup(port, temporary):
    need(sys.stdin.isatty(), '직접 입력할 수 있는 터미널에서 실행하세요.')
    print('2.4 GHz WPA2/WPA3 Wi-Fi 정보와 OpenAI API 키를 이 보드에 등록합니다.')
    print('비밀번호와 키는 입력 중 보이지 않으며 Mac 파일에 저장되지 않습니다.')
    # Refuse getpass's fallback to a visible prompt in an unsuitable terminal.
    with warnings.catch_warnings():
        warnings.simplefilter('error', getpass.GetPassWarning)
        ssid=getpass.getpass('Wi-Fi 이름 (숨김) > ').encode()
        password=getpass.getpass('Wi-Fi 비밀번호 > ').encode()
        key=getpass.getpass('OpenAI API 키 > ').strip().encode()
    need(1<=len(ssid)<=32 and b'\0' not in ssid, 'Wi-Fi 이름은 UTF-8로 1~32바이트여야 합니다.')
    need((8<=len(password)<=63 or re.fullmatch(rb'[a-fA-F0-9]{64}',password))
         and b'\0' not in password, '비밀번호는 8~63바이트 또는 64자리 16진수여야 합니다.')
    need(16<=len(key)<=511 and all(33<=b<=126 for b in key), 'API 키 형식을 확인하세요.')
    request(port,b'SET '+b' '.join(v.hex().encode() for v in (ssid,password,key)),quiet=True)
    print('Wi-Fi 연결과 시각 동기화를 기다립니다.')
    until=time.monotonic()+75
    while time.monotonic()<until:
        time.sleep(1)
        state=request(port,b'STATUS',timeout=5,quiet=True)
        if state.get('ready') and state.get('key'):
            break
    else:
        raise RuntimeError('Wi-Fi 연결 또는 시각 동기화 실패. 입력값과 인터넷 연결을 확인하세요. 저장하지 않았습니다.')
    if not temporary:
        request(port,b'SAVE',quiet=True)
        need(request(port,b'STATUS',quiet=True).get('saved')==1, '설정을 다시 확인하세요.')
        print('보드에 저장했습니다. 이후 전원을 켜면 Wi-Fi에 다시 연결합니다.')
    else:
        print('이번 부팅 동안만 적용했습니다. 이전 저장값은 유지됩니다.')
    print('API 키 인증은 대화를 시작할 때 이뤄집니다. BOOT 버튼을 짧게 눌러 시작하거나 중지하세요.')
    print('대화를 시작하면 마이크 음성이 OpenAI에 전송되고 사용료가 발생할 수 있습니다.')


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('action',choices=['status','test','audio','scan','peer','setup','temporary','forget','start','stop','volume'])
    ap.add_argument('--percent',type=int,choices=range(101),metavar='0-100')
    args=ap.parse_args()
    with open_port() as port:
        state=request(port,b'STATUS',timeout=20)
        if args.action=='status': return
        if args.action in ('setup','temporary'):
            need(not state.get('busy'), '대화를 먼저 중지하세요.')
            need(state.get('radio') and state.get('sdk'), '무선 또는 Live 초기화 실패')
            if args.action=='setup':
                print('기기에 설정을 암호화해 저장합니다. 저장 키도 보드에 있어 플래시 전체를 읽으면 노출될 수 있습니다.')
            setup(port, args.action=='temporary')
        elif args.action=='forget':
            if input('보드의 Live 설정만 삭제하려면 ERASE 입력 > ')=='ERASE':
                request(port,b'FORGET')
        elif args.action=='volume':
            need(args.percent is not None,'--percent 0~100을 지정하세요.')
            request(port,b'VOLUME '+str(args.percent).encode())
        elif args.action=='test':
            need(not state.get('busy'), '세션이 실행 중입니다.')
            failed=[]
            for op in (b'AUDIO',b'SCAN',b'PEER'):
                try:
                    request(port,op)
                except RuntimeError as e:
                    print(e,flush=True)
                    failed.append(op.decode())
            end=request(port,b'STATUS')
            need(end.get('sdk') and end.get('radio') and not end.get('busy') and not failed,
                 '검사 실패 '+','.join(failed))
            print('P4 SELFTEST PASS')
        else:
            request(port,args.action.upper().encode())


if __name__=='__main__':
    try:
        main()
    except (RuntimeError, serial.SerialException, EOFError, KeyboardInterrupt, getpass.GetPassWarning) as e:
        sys.exit(str(e) or '중단했습니다.')
