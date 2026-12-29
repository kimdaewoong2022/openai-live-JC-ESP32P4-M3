"""Local interactive controls. Only print fixed device events and counters."""
import sys
import time
import serial
from control import open_port, request


def show(port):
    st = request(port, b'STATUS', timeout=20, quiet=True)
    print('Wi-Fi와 시각 동기화 %s  ·  API 키 %s  ·  세션 %s  ·  음량 %d%%' %
          ('완료' if st['ready'] else '대기',
           '등록됨' if st['key'] else '미등록',
           '진행 중' if st['busy'] else '대기', st['volume']))
    return st


def main():
    print('\nOpenAI Live   /   JC-ESP32P4-M3')
    print('대화를 시작하면 마이크 음성이 OpenAI로 전송되며 API 요금이 발생할 수 있습니다.')
    with open_port() as port:
        while True:
            print()
            st = show(port)
            print('[1] 대화 시작   [2] 중지   [3] 음량   [4] 스피커·마이크 검사   [Q] 창 닫기')
            choice = input('선택 (Return으로 상태 갱신) > ').strip().lower()
            if choice == 'q':
                if st['busy']:
                    print('창을 닫아도 대화는 계속됩니다. BOOT 버튼을 짧게 누르면 중지됩니다.')
                return
            try:
                if choice=='1':
                    if not st['ready'] or not st['key']:
                        print('저장된 Wi-Fi 연결을 기다리거나 이 창을 닫고 Setup.command로 등록하세요.')
                        continue
                    request(port, b'START')
                    print('연결 중입니다. 보드 BOOT 버튼으로도 중지할 수 있습니다.')
                    until = time.monotonic()+40
                    while time.monotonic()<until:
                        line = port.readline(512).decode('ascii','replace').strip()
                        if line.startswith('P4 LIVE active=1'):
                            print('연결됐습니다. 말씀하세요.')
                            break
                        if line.startswith('P4 LIVE end='):
                            print('세션이 종료됐습니다.')
                            break
                        if line.startswith('ESP-ROM:'):
                            print('보드가 재부팅됐습니다.')
                            break
                elif choice=='2':
                    request(port,b'STOP')
                elif choice=='3':
                    volume=input('음량 0~100 > ').strip()
                    if volume.isdecimal() and len(volume)<=3 and 0<=int(volume)<=100:
                        request(port,('VOLUME %d' % int(volume)).encode())
                elif choice=='4':
                    request(port, b'AUDIO')
                    print('스피커·마이크 검사를 통과했습니다.')
            except RuntimeError as e:
                print(e)


if __name__=='__main__':
    try:
        main()
    except (RuntimeError,serial.SerialException,KeyboardInterrupt,EOFError) as e:
        sys.exit(str(e) or '창을 닫습니다. 실행 중인 대화는 BOOT 버튼으로 중지하세요.')
