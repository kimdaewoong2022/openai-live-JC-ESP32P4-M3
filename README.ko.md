# JC-ESP32P4-M3용 OpenAI Live

[English](README.md) · **한국어** · [빌드와 검사](docs/DEVELOPMENT.md) · [Apache-2.0](LICENSE)

GUITION JC-ESP32P4-M3-DEV에서 한국어로 대화하고 나와 AI의 말을 실시간 자막으로 확인합니다. 대화를 마치면 보드가 요약을 만들고, USB 키보드처럼 Mac의 커서 위치에 요약이나 전체 대화를 입력합니다.

**작성자** [kimdaewoong2022](https://github.com/kimdaewoong2022) · **펌웨어** 1.5.0 · **사용한 오픈소스** [OpenAI Live SDK for ESP32](https://github.com/openai/openai-live-esp32)

## 실물 사진

<p align="center">
  <a href="docs/photos/jc-esp32p4-m3.png"><img src="docs/photos/jc-esp32p4-m3.png" width="600" alt="JC-ESP32P4-M3에서 실행 중인 OpenAI Live 홈 화면과 대화 종료 후 한글 자막, 보드 뒷면"></a>
</p>

왼쪽 위는 외장 스피커를 연결한 홈 화면입니다. 오른쪽 위에는 대화 종료 후 한글 자막과 USB 키보드가 연결돼 활성화된 **대화 내용 출력** 버튼이 보입니다. 아래는 보드 뒷면입니다. [원본 크기로 보기](docs/photos/jc-esp32p4-m3.png)

## 화면으로 보는 사용 순서

| 1 · 대화 시작 | 2 · 실시간 한글 자막 | 3 · 요약 또는 전체 대화 선택 |
|:---:|:---:|:---:|
| ![음량과 대화 시작 버튼이 있는 홈 화면](docs/screens/motion-home.gif) | ![나와 AI의 문답이 구분되는 자막 화면](docs/screens/chat.png) | ![입력 방식과 출력할 내용을 선택하는 화면](docs/screens/export-confirm.png) |

화면은 실제 펌웨어의 렌더러에 가상의 Wi-Fi 이름과 예시 문답을 넣어 캡처했습니다. [대화 중 애니메이션 보기](docs/screens/motion-chat.gif)

## 준비물과 연결

테스트한 보드는 ESP32-P4 리비전 1.3, 16 MiB 플래시, 32 MiB PSRAM을 탑재했습니다. 480 × 800 세로 화면과 GT911 터치, ES8311 오디오 코덱, 내장 마이크, ESP32-C6 Wi-Fi 모듈을 사용합니다. 스피커는 **CN1** 단자에 연결합니다. 음성은 24 kHz 모노로 처리합니다.

| 보드에 표시된 단자 | 용도 |
|---|---|
| **USB2** · Serial/JTAG | 기존 펌웨어 백업, 설치, 진단 |
| **USB3** · 고속 USB | Mac에서 USB 키보드로 인식, 별도 수신 앱 없이 입력 |

데이터 케이블 한 개를 사용합니다. 대화 내용을 출력하려면 **대화를 시작하기 전에** 케이블을 USB3로 옮기세요. USB가 유일한 전원이면 케이블을 뽑을 때 보드의 임시 대화 기록이 사라집니다.

## 빌드와 설치

[ESP-IDF v5.5.6](https://github.com/espressif/esp-idf/releases/tag/v5.5.6)을 `esp32p4` 대상으로 설치하고 `export.sh`로 개발 환경을 활성화합니다. macOS에서 Git, CMake, Ninja, Python 3.12 이상, esptool 4.14.0, pyserial 3.5를 사용합니다. 빌드에는 API 키가 필요하지 않습니다.

```sh
git clone https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3.git
cd openai-live-JC-ESP32P4-M3
./scripts/prepare.sh
./firmware/build.sh
```

준비 스크립트가 지정된 버전의 의존성을 내려받습니다. 빌드 결과는 `firmware/build/jc_p4_live.bin`입니다. 설치할 보드 한 대만 USB2로 연결하고 시리얼 모니터를 닫습니다.

**먼저 원본을 백업하세요.** [설치 도구](install.py)는 테스트한 보드와 플래시 구성이 같은 기기만 지원합니다. 원래 출고 이미지, 칩과 플래시 종류, 보안 설정, 파티션 표, 설정 저장 공간이 조건과 다르면 중단합니다. 검사를 통과하지 못한 경우 파티션 구성을 먼저 확인하세요. 일반 `idf.py flash`나 전체 지우기를 실행하면 기존 파티션 표와 데이터가 손상될 수 있습니다.

```sh
# 처음에만 원본 백업
python device.py backup
python device.py verify

# 설치 가능 여부 확인 후 앱만 기록
python install.py preflight
python install.py install
```

설치 확인 문구가 나오면 `JC-ESP32P4-M3-DEV`를 입력합니다. 설치 도구는 16 MiB 전체를 대조하고 `0x20000`에서 시작하는 7 MiB 앱 영역 안에만 기록합니다. **업데이트와 복원에 필요한 `backups/` 폴더 전체를 개인 보관하세요.** 업데이트할 때는 다시 빌드하고 기존 백업을 검증한 뒤 설치 도구의 두 명령을 실행합니다.

## 첫 대화 시작하기

| 설정 | Wi-Fi 연결 | 듣는 중 |
|:---:|:---:|:---:|
| ![Wi-Fi, API 키, 음량, 테스트 메뉴](docs/screens/settings.png) | ![예시 네트워크 목록](docs/screens/wifi.png) | ![말씀을 기다리는 화면](docs/screens/listening.png) |

1. **설정 → Wi-Fi**에서 2.4 GHz WPA2/WPA3 개인용 네트워크를 선택하고 비밀번호를 입력합니다. **연결됨**이 표시될 때까지 기다립니다.
2. **설정 → OpenAI API 키**에서 직접 입력하거나, 같은 신뢰할 수 있는 Wi-Fi에 연결된 휴대폰으로 5분 안에 일회용 QR 코드를 스캔합니다. 휴대폰에서는 키를 입력하기 전에 보드와 휴대폰의 인증서 SHA-256 지문 전체가 일치하는지 확인하세요. 확인이 어렵거나 지문이 다르면 취소하고 직접 입력하세요. 마지막으로 보드에서 키 등록을 승인합니다.
3. **자막 미리보기**로 예시 대화를 보거나 **설정 → 스피커와 마이크 검사**로 음향 장치를 확인할 수 있습니다.
4. **대화 시작**을 누르고 **듣는 중**이 표시되면 말합니다. 자막에서 **나**와 **AI**를 구분할 수 있습니다. 이전 자막을 스크롤해 보거나 음량을 바꾸고 **마이크 끄기**로 음소거할 수 있습니다. 대화를 마치려면 **대화 종료**를 누릅니다.

실제 음성 대화에서는 마이크 소리가 OpenAI로 전송되고 API 요금이 발생할 수 있습니다. 사용하는 계정에 [펌웨어에서 지정한 모델](firmware/main/p4_live.c)의 접근 권한이 필요합니다.

## 텍스트 편집기와 다른 입력란에 대화 출력하기

| 대화 종료 후 | 입력 중 | USB 미연결 |
|:---:|:---:|:---:|
| ![대화 내용 출력 버튼](docs/screens/export-ready.png) | ![진행률과 입력 중지 버튼](docs/screens/export-progress.png) | ![출력 버튼이 비활성화된 모습](docs/screens/export-offline.png) |

1. 종료 화면에서 **홈으로**를 누르기 전에 **대화 내용 출력**을 누릅니다. **요약** 또는 **전체 대화**를 선택합니다.
2. Mac과 보드의 입력 방식을 일치시킵니다. 기본값인 **두벌식**은 영문을 알파벳 이름의 한글 발음으로 입력합니다. 영문 철자까지 유지하려면 Mac에 **유니코드 16진수 입력**을 추가하고 보드에서도 **Unicode Hex Input**을 선택합니다.
3. Mac에서 원하는 문서나 입력란을 클릭하고 보드에서 **입력 시작**을 누릅니다. 입력이 끝날 때까지 커서를 옮기거나 다른 키를 누르지 마세요. **입력 중지**를 누르면 이미 입력된 글자는 남습니다. **다시 입력**은 처음부터 시작합니다.

USB3가 키보드로 인식되지 않았거나 자막이 없으면 출력 버튼이 비활성화됩니다. 보드는 Mac의 현재 입력 위치를 확인할 수 없습니다. 터미널이나 비밀번호 칸은 피하세요. Enter와 Tab을 보내지 않고 문답을 ` / `로 구분해 한 줄에 입력합니다. 먼저 빈 문서를 열고 [설정 → USB 키보드 테스트](docs/screens/export-test.png)에서 `한글 입력 123`을 시험해 보세요.

### 요약과 개인정보

- [보드의 요약기](firmware/main/note_text.c)는 주요 문답을 최대 3쌍, 사용자가 명시한 결정과 할 일을 각각 최대 2개씩 추립니다. 추가 API 호출 없이 처리합니다. 맥락이 빠지거나 분류가 부정확할 수 있어 중요한 내용은 전체 대화와 비교하세요.
- 대화 종료를 누르기 전까지 도착한 자막을 최대 2 MiB의 휘발성 메모리에 보관합니다. 아직 자막으로 도착하지 않은 마지막 말은 빠질 수 있습니다. 용량을 넘으면 일부 기록임을 표시합니다. 종료 화면을 떠나거나 다음 대화를 시작하거나 전원이 꺼지면 출력용 기록이 사라집니다.
- Wi-Fi 정보와 API 키를 저장할 수 있습니다. 암호화 키가 같은 플래시에 있으므로 보드와 백업을 안전하게 보관하세요. API 키, 개인 대화, 등록용 QR 코드, 플래시 백업은 공개하지 마세요. [원본 복원과 로컬 검사](docs/DEVELOPMENT.md)

## 사용한 오픈소스와 라이선스

[OpenAI Live SDK for ESP32](https://github.com/openai/openai-live-esp32)의 [4d7aacd 버전](https://github.com/openai/openai-live-esp32/tree/4d7aacd963479d09f14b685946e8e4d0c42b8fa2)을 기반으로 한 독립적인 보드 이식 프로젝트입니다. [포함된 SDK 코드](vendor/openai-live-esp32)에는 이 보드의 실시간 자막과 오디오 재생, 전송 처리를 위한 수정이 있습니다. [변경 고지](NOTICE), [SDK 저작권](vendor/openai-live-esp32/NOTICE), [외부 라이선스](vendor/openai-live-esp32/THIRD_PARTY_NOTICES.md)를 확인하세요.

보드 이식 코드 © 2026 kimdaewoong2022. [Apache-2.0](LICENSE)을 적용합니다. [Noto Sans KR 글꼴](docs/NotoSansKR-OFL.txt), [Nayuki QR 코드 생성기](vendor/qrcodegen/qrcodegen.c) 등 외부 저작물은 각 라이선스를 따릅니다.
