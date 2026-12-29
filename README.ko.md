# JC-ESP32P4-M3용 OpenAI Live

[English](README.md) · **한국어** · [빌드와 검사](docs/DEVELOPMENT.md) · [Apache-2.0](LICENSE)

GUITION JC-ESP32P4-M3-DEV에서 대화 언어를 선택하면 보드 화면과 휴대폰 API 키 등록 안내도 같은 언어로 바뀝니다. 한국어를 포함한 다섯 언어로 대화하고 나와 AI의 말을 실시간 자막으로 확인할 수 있습니다. 대화를 마치면 보드가 요약을 만들고, USB 키보드처럼 Mac의 커서 위치에 요약이나 전체 대화를 입력합니다.

**작성자** [kimdaewoong2022](https://github.com/kimdaewoong2022) · **펌웨어** 1.7.0 · **사용한 오픈소스** [OpenAI Live SDK for ESP32](https://github.com/openai/openai-live-esp32)

**[개발 환경 없이 간편 설치](#간편-설치)** · [설치 ZIP 다운로드](https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3/releases/download/v1.7.0/OpenAI-Live-JC-ESP32P4-M3-v1.7.0-installer.zip) · [GitHub Releases](https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3/releases/tag/v1.7.0)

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

## 대화 언어 선택

| 언어 선택 | 영어 홈 화면 | 영어 설정 화면 |
|:---:|:---:|:---:|
| ![다섯 언어를 원래 이름으로 표시한 선택 화면](docs/screens/language.png) | ![영어로 바뀐 홈 화면과 대화 시작 버튼](docs/screens/home-en.png) | ![영어로 바뀐 Wi-Fi, 키 등록, 언어 및 오디오 설정](docs/screens/settings-en.png) |

1. 홈 화면이나 **설정**에서 지구본 아이콘이 있는 **대화 언어**를 누릅니다. 언어를 선택하면 **화면이 즉시 바뀝니다**. 예를 들어 **English**를 선택하면 아래쪽 **완료** 버튼이 **Done**으로 바뀝니다. 이 버튼을 눌러 이전 화면으로 돌아갑니다.
2. 재부팅해도 선택한 언어가 유지됩니다. 새 QR 코드를 스캔하면 휴대폰의 API 키 등록 페이지도 같은 언어로 열립니다. 한국어로 돌아가려면 지구본을 누르고 목록에서 **한국어**를 선택하세요. 각 언어 이름은 항상 원래 문자로 표시됩니다.
3. **자막 미리보기**에서 마이크나 네트워크를 사용하지 않고 예시를 확인하세요. 음성 답변과 자막에는 다음 대화부터 선택이 적용됩니다. 대화 중이라면 먼저 종료한 뒤 언어를 바꾸세요.

| 언어별 홈 화면 | 언어 메뉴 → 돌아가기 버튼 | 자막 미리보기 | USB 키보드 테스트 문구 |
|---|---|---|---|
| [한국어](docs/screens/home.png) (기본값) | 대화 언어 → 완료 | [한국어](docs/screens/preview.png) | `한글 입력 123` |
| [English](docs/screens/home-en.png) | Language → Done | [영어](docs/screens/preview-en.png) | `English test 123` |
| [日本語](docs/screens/home-ja.png) | 会話の言語 → 完了 | [일본어](docs/screens/preview-ja.png) | `日本語入力 123` |
| [简体中文](docs/screens/home-zh.png) | 对话语言 → 完成 | [중국어 표준어·간체](docs/screens/preview-zh.png) | `中文输入 123` |
| [Español](docs/screens/home-es.png) | Idioma → Listo | [스페인어](docs/screens/preview-es.png) | `Prueba 123` |

자막에는 서비스가 인식한 말이 표시되며 다른 언어로 자동 번역하지 않습니다. 한글 전체, 가나, 일본어·중국어에서 많이 쓰는 한자, 스페인어 악센트 문자를 지원합니다. 드문 문자는 네모로 표시될 수 있으며 일본어와 중국어가 공유하는 한자는 일본어 자형으로 표시합니다.

## 준비물과 연결

테스트한 보드는 ESP32-P4 리비전 1.3, 16 MiB 플래시, 32 MiB PSRAM을 탑재했습니다. 480 × 800 세로 화면과 GT911 터치, ES8311 오디오 코덱, 내장 마이크, ESP32-C6 Wi-Fi 모듈을 사용합니다. 스피커는 **CN1** 단자에 연결합니다. 음성은 24 kHz 모노로 처리합니다.

| 보드에 표시된 단자 | 용도 |
|---|---|
| **USB2** · Serial/JTAG | 기존 펌웨어 백업, 설치, 진단 |
| **USB3** · 고속 USB | Mac에서 USB 키보드로 인식, 별도 수신 앱 없이 입력 |

데이터 케이블 한 개를 사용합니다. 대화 내용을 출력하려면 **대화를 시작하기 전에** 케이블을 USB3로 옮기세요. USB가 유일한 전원이면 케이블을 뽑을 때 보드의 임시 대화 기록이 사라집니다.

## 간편 설치

**[v1.7.0 설치 ZIP 다운로드](https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3/releases/download/v1.7.0/OpenAI-Live-JC-ESP32P4-M3-v1.7.0-installer.zip)** · [릴리스 안내와 검증 파일](https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3/releases/tag/v1.7.0)

제조사 출고 펌웨어가 남아 있는 **JC-ESP32P4-M3-DEV**의 최초 설치용입니다. ESP32-P4 리비전 **1.3**, 16 MiB 플래시, [지원하는 파티션 구성](install.py)이 필요합니다. ZIP에 펌웨어가 들어 있습니다. Web Serial을 지원하는 PC용 Chrome 또는 Edge와 USB 데이터 케이블만 준비하세요. 터미널과 개발 도구, API 키 없이 설치할 수 있습니다.

1. **설치 ZIP**의 압축을 풀고 Chrome 또는 Edge로 `install.html`을 엽니다. GitHub에서 직접 받을 때는 **Assets**에서 파일명이 `-installer.zip`으로 끝나는 항목을 고르세요. *Source code*는 개발용 소스입니다.
2. 시리얼 모니터를 닫고 다른 ESP 보드를 분리한 뒤 설치할 보드 한 대만 **USB2**에 연결합니다. **연결하고 백업하기**를 누르고 Espressif USB Serial/JTAG 포트를 선택하면 보드가 다운로드 모드로 전환됩니다.
3. **백업 저장**을 눌러 `before-live.bin`(16 MiB)을 개인 폴더에 보관합니다. **저장한 백업 선택**을 눌러 방금 저장한 파일을 다시 고르세요. 컴퓨터에서 원본과 일치하는지 확인한 뒤 설치 버튼이 켜집니다. 백업은 복구에 필요하며 비밀번호가 포함될 수 있으니 공유하지 마세요.
4. **펌웨어 1.7.0 설치**를 누릅니다. **설치 완료**가 나타날 때까지 창을 닫거나 케이블을 뽑지 마세요. 앱 영역(`0x20000`)에 기록하고 플래시 전체를 검증한 뒤 재부팅합니다. 자동으로 재시작되지 않으면 **검증 완료 후에만** RESET을 한 번 누르세요.
5. 홈 화면에서 [Wi-Fi와 본인의 API 키를 설정](#첫-대화-시작하기)합니다. 설치기는 오프라인으로 작동하며 비밀번호나 API 키를 입력받지 않습니다.

**포트가 보이지 않으면** USB2 단자와 데이터 케이블을 확인하고 시리얼 포트를 사용하는 프로그램을 닫으세요. 필요하면 BOOT를 누른 채 RESET을 한 번 누르고 BOOT를 놓은 뒤 다시 연결합니다. 보드 또는 파티션 검사에 실패하면 그대로 중단하세요. 플래시 전체를 지우거나 보안 설정을 변경하지 마세요. 기록 도중 중단됐다면 원본 백업을 보관하고 복구 방법을 확인한 뒤 진행하세요.

**이미 OpenAI Live를 사용 중이라면** 이 설치기는 최초 설치만 지원합니다. 개발자용 업데이트·복원 명령에는 명령줄 도구가 처음 만든 백업 폴더가 필요합니다. 브라우저 백업에는 플래시 원본만 저장되며 명령줄 도구의 기기 등록 기록은 포함되지 않습니다.

<details>
<summary>앱 바이너리와 파일 무결성 확인</summary>

[앱 .bin 다운로드](https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3/releases/download/v1.7.0/OpenAI-Live-JC-ESP32P4-M3-v1.7.0.bin) · [SHA-256 검증값](https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3/releases/download/v1.7.0/SHA256SUMS.txt) · [외부 라이선스 고지](https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3/releases/download/v1.7.0/THIRD-PARTY-NOTICES.txt)

바이너리는 지원하는 보드의 **`0x20000`에서 시작하는 7 MiB 앱 영역** 전용입니다. `0x0`에 쓰지 마세요. 부트로더, 파티션 표, 제조사 데이터는 들어 있지 않습니다. 설치 ZIP에도 동일한 바이너리가 포함돼 있습니다. 다운로드한 파일의 SHA-256을 `SHA256SUMS.txt`에서 같은 이름의 항목과 비교할 수 있습니다. 오디오 코덱은 Espressif 제품 전용입니다. 재배포 시 고지 파일을 함께 제공하세요.

</details>

## 소스에서 빌드와 설치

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

1.7.0으로 업데이트하면 저장한 Wi-Fi 정보와 API 키가 유지됩니다. 1.6.0에서 선택한 언어로 부팅 직후부터 화면이 표시됩니다. 1.5.0에서 업데이트하면 기본 언어는 한국어입니다. 설정을 새로 저장하면 1.5.0 펌웨어에서는 새 형식을 읽을 수 없습니다.

## 첫 대화 시작하기

| 설정 | Wi-Fi 연결 | 듣는 중 |
|:---:|:---:|:---:|
| ![Wi-Fi, API 키, 음량, 테스트 메뉴](docs/screens/settings.png) | ![예시 네트워크 목록](docs/screens/wifi.png) | ![말씀을 기다리는 화면](docs/screens/listening.png) |

1. **설정 → Wi-Fi**에서 2.4 GHz WPA2/WPA3 개인용 네트워크를 선택하고 비밀번호를 입력합니다. **연결됨**이 표시될 때까지 기다립니다.
2. **설정 → OpenAI API 키**에서 직접 입력하거나, 같은 신뢰할 수 있는 Wi-Fi에 연결된 휴대폰으로 5분 안에 일회용 QR 코드를 스캔합니다. 휴대폰에서는 키를 입력하기 전에 보드와 휴대폰의 인증서 SHA-256 지문 전체가 일치하는지 확인하세요. 확인이 어렵거나 지문이 다르면 취소하고 직접 입력하세요. 마지막으로 보드에서 키 등록을 승인합니다.
3. **자막 미리보기**로 예시 대화를 보거나 **설정 → 스피커와 마이크 검사**로 음향 장치를 확인할 수 있습니다.
4. **대화 시작**을 누르고 **듣는 중**이 표시되면 말합니다. 한국어 자막에서 **나**와 **AI**를 구분할 수 있습니다. 이전 자막을 스크롤해 보거나 음량을 바꾸고 **마이크 끄기**로 음소거할 수 있습니다. 대화를 마치려면 **대화 종료**를 누릅니다.

실제 음성 대화에서는 마이크 소리가 OpenAI로 전송되고 API 요금이 발생할 수 있습니다. 사용하는 계정에 [펌웨어에서 지정한 모델](firmware/main/p4_live.c)의 접근 권한이 필요합니다.

## 텍스트 편집기와 다른 입력란에 대화 출력하기

| 대화 종료 후 | 입력 중 | USB 미연결 |
|:---:|:---:|:---:|
| ![대화 내용 출력 버튼](docs/screens/export-ready.png) | ![진행률과 입력 중지 버튼](docs/screens/export-progress.png) | ![출력 버튼이 비활성화된 모습](docs/screens/export-offline.png) |

1. 종료 화면에서 **홈으로**를 누르기 전에 **대화 내용 출력**을 누릅니다. **요약** 또는 **전체 대화**를 선택합니다.
2. 영어·일본어·중국어·스페인어 대화라면 Mac의 입력 소스를 **유니코드 16진수 입력**으로 맞추세요. 보드는 **Unicode Hex Input**과 **전체 대화**를 기본으로 선택합니다. 한국어는 기본값인 **두벌식**에서 영문을 알파벳 이름의 한글 발음으로 입력합니다. 영문 철자까지 유지하려면 Mac과 보드 모두 **Unicode Hex Input**을 선택합니다.
3. Mac에서 원하는 문서나 입력란을 클릭하고 보드에서 **입력 시작**을 누릅니다. 입력이 끝날 때까지 커서를 옮기거나 다른 키를 누르지 마세요. **입력 중지**를 누르면 이미 입력된 글자는 남습니다. **다시 입력**은 처음부터 시작합니다.

USB3가 키보드로 인식되지 않았거나 자막이 없으면 출력 버튼이 비활성화됩니다. 보드는 Mac의 현재 입력 위치를 확인할 수 없습니다. 터미널이나 비밀번호 칸은 피하세요. Enter와 Tab을 보내지 않고 문답을 ` / `로 구분해 한 줄에 입력합니다. 먼저 빈 문서를 열고 [설정 → USB 키보드 테스트](docs/screens/export-test.png)에서 [언어별 테스트 문구](#대화-언어-선택)가 입력되는지 확인하세요.

### 요약과 개인정보

- [보드의 요약기](firmware/main/note_text.c)는 주요 문답을 최대 3쌍, 사용자가 명시한 결정과 할 일을 각각 최대 2개씩 추립니다. 추가 API 호출 없이 처리합니다. 맥락이 빠지거나 분류가 부정확할 수 있어 중요한 내용은 전체 대화와 비교하세요.
- 대화 종료를 누르기 전까지 도착한 자막을 최대 2 MiB의 휘발성 메모리에 보관합니다. 아직 자막으로 도착하지 않은 마지막 말은 빠질 수 있습니다. 용량을 넘으면 일부 기록임을 표시합니다. 종료 화면을 떠나거나 다음 대화를 시작하거나 전원이 꺼지면 출력용 기록이 사라집니다.
- Wi-Fi 정보와 API 키를 저장할 수 있습니다. 암호화 키가 같은 플래시에 있으므로 보드와 백업을 안전하게 보관하세요. API 키, 개인 대화, 등록용 QR 코드, 플래시 백업은 공개하지 마세요. [원본 복원과 로컬 검사](docs/DEVELOPMENT.md)

## 사용한 오픈소스와 라이선스

[OpenAI Live SDK for ESP32](https://github.com/openai/openai-live-esp32)의 [4d7aacd 버전](https://github.com/openai/openai-live-esp32/tree/4d7aacd963479d09f14b685946e8e4d0c42b8fa2)을 기반으로 한 독립적인 보드 이식 프로젝트입니다. [포함된 SDK 코드](vendor/openai-live-esp32)에는 이 보드의 실시간 자막과 오디오 재생, 전송 처리를 위한 수정이 있습니다. [변경 고지](NOTICE), [SDK 저작권](vendor/openai-live-esp32/NOTICE), [외부 라이선스](vendor/openai-live-esp32/THIRD_PARTY_NOTICES.md)를 확인하세요.

보드 이식 코드 © 2026 kimdaewoong2022. [Apache-2.0](LICENSE)을 적용합니다. [Noto Sans KR·JP·SC 글꼴](docs/NotoSansKR-OFL.txt), [Nayuki QR 코드 생성기](vendor/qrcodegen/qrcodegen.c) 등 외부 저작물은 각 라이선스를 따릅니다.
