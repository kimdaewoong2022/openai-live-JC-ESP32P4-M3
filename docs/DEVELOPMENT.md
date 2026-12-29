# Build, test and recovery · 개발 및 복원

[English](../README.md) · [한국어](../README.ko.md)

## Development environment · 개발 환경

Use [ESP-IDF v5.5.6](https://github.com/espressif/esp-idf/tree/v5.5.6) with the P4 toolchain and its activated Python environment. The following example assumes a new installation under `$HOME/esp`. Use Python 3.12 or later for the SDK dependency preparation scripts.

ESP-IDF가 이미 설치돼 있다면 해당 버전의 `export.sh`를 실행하세요. 새 환경을 만드는 예시는 다음과 같습니다. 아래 준비 과정은 보드에 기록하지 않습니다.

```sh
mkdir -p "$HOME/esp"
git clone --branch v5.5.6 --recursive https://github.com/espressif/esp-idf.git "$HOME/esp/esp-idf-5.5.6"
"$HOME/esp/esp-idf-5.5.6/install.sh" esp32p4
. "$HOME/esp/esp-idf-5.5.6/export.sh"
python -m pip show esptool pyserial
```

From the project root, run `./scripts/prepare.sh` then `./firmware/build.sh`. [The manifest](../firmware/main/idf_component.yml) pins the five Espressif components. The [SDK preparation script](../vendor/openai-live-esp32/tools/prepare_peer.py) stages the peer dependencies under `.tools/`. The application build uses this cache. Keep the activated environment when running Python commands. The board tools use esptool 4.14.x and pyserial 3.5.

프로젝트 루트에서 `./scripts/prepare.sh`와 `./firmware/build.sh`를 차례로 실행합니다. 의존성은 `.tools/`에 준비됩니다. 빌드와 보드 관리 도구 모두 같은 Python 환경을 사용합니다. 최상위 `build.sh`는 RAM 진단 전용입니다.

## Offline tests · 보드 없이 검사

The native tests use a C/C++ compiler, AddressSanitizer and UndefinedBehaviorSanitizer. Install Pillow for GIF generation. The screen test uses macOS `sips` or ImageMagick and verifies the synthetic QR fixture with Swift on macOS. Images generated in `results/screens/` are local. The README uses a reviewed selection in `docs/screens/`.

화면 검사는 실제 펌웨어 렌더러에 가상 데이터를 넣어 동작합니다. 로컬 검사 결과를 통째로 공유하지 마세요. README용으로 선별한 화면은 `docs/screens/`에 있습니다.

```sh
python -m pip install Pillow
./test-ui.sh
./test-motion.sh
./test-notes.sh
python -B -m unittest discover -s tests -p 'test_public_device.py' -v
c++ -std=c++17 -Ivendor/openai-live-esp32/components/live_esp32 tests/loss_test.cpp -o .tools/test-loss
.tools/test-loss
```

Optional compile checks · 선택 빌드 검사

```sh
./voice-link/check.sh
./build.sh core
./build.sh audio
```

`voice-link` only checks that the voice stack links. `build.sh` creates RAM diagnostics. Do not use these outputs as flash images. The [archived receiver](../legacy/README.md) is separate from the USB3 keyboard implementation.

`voice-link`는 음성 라이브러리 링크만 검사합니다. RAM 진단용 결과물은 플래시에 설치하지 마세요. [이전 Mac 수신기](../legacy/README.md)는 현재 버전의 USB3 입력 기능에 필요하지 않습니다.

## Package a release · 배포 파일 만들기

Start with a clean application build from this checkout. Use Node.js 24 with npm and the activated IDF environment. Only maintainers need these steps. The two license downloads are checked against pinned SHA-256 values. The installer itself contains its dependencies and works offline.

이 저장소의 소스로 앱을 새로 빌드하고 Node.js 24와 npm, ESP-IDF 환경을 준비합니다. 다음은 배포 파일을 만드는 절차입니다. 외부 라이선스 원문 두 건을 내려받아 고정된 해시와 대조합니다. 완성한 설치기는 인터넷 연결 없이 실행됩니다.

```sh
npm --prefix installer ci --ignore-scripts --no-audit --no-fund
npm --prefix installer run build
npm --prefix installer test
python -B scripts/firmware_notices.py installer/dist
python -B scripts/package_release.py
(cd installer/dist && shasum -a 256 -c SHA256SUMS.txt)
```

Only publish the versioned application `.bin`, `-installer.zip`, `SHA256SUMS.txt` and `THIRD-PARTY-NOTICES.txt` from `installer/dist/`. The browser tests use synthetic flash with a simulated Web Serial port. They cannot verify physical USB timing or boot on a particular board. Never attach a flash read, backup or build directory.

`installer/dist/`에서 버전이 붙은 앱 `.bin`과 `-installer.zip`, `SHA256SUMS.txt`, `THIRD-PARTY-NOTICES.txt` 네 파일만 배포합니다. 모의 USB 시험은 실제 보드의 통신이나 부팅을 확인할 수 없습니다. 플래시 백업과 빌드 폴더는 공개하지 마세요.

## Restore the original app · 원본 앱 복원

These commands are for devices enrolled by `device.py backup` before installation. The browser installer saves a standalone private flash copy. Keep that copy with its original board. It is not a command-line enrollment directory.

아래 명령은 설치 전 `device.py backup`으로 등록한 기기용입니다. 브라우저 설치기에서 저장한 백업은 기기별 플래시 원본 파일입니다. 해당 보드와 함께 보관하세요. 명령줄 도구에 필요한 기기 등록 정보는 별도로 생성되지 않습니다.

**Only for intentional recovery.** Stop the conversation, connect the original board via USB2, close serial monitors and keep power stable. The first command removes saved Live credentials after `ERASE` confirmation. The last command writes the original app from this board’s verified backup after `JC-ESP32P4-M3-DEV` confirmation. It preserves the current NVS and data partitions. This is an application restore, not a factory reset.

**원래 앱으로 돌아갈 때만 실행하세요.** 먼저 대화를 종료하고 원래 보드를 USB2에 연결합니다. 시리얼 모니터를 닫고 전원을 유지하세요. 첫 명령에서 `ERASE`로 승인하면 저장된 Live 설정이 삭제됩니다. 마지막 명령에서 `JC-ESP32P4-M3-DEV`로 승인하면 원본 백업에서 앱 영역을 복원합니다. 현재 NVS 및 데이터 파티션은 그대로 둡니다.

```sh
python control.py forget
python device.py verify
python install.py restore-app
```

Never substitute a different device’s backup. Each checkout binds its local backup to one device. The expected factory app starts at `0x20000` and the settings sectors start at `0xFE0000`. The [partition CSV](../firmware/partitions.csv) is used for image-size checks. Do not install it over the factory table.

백업은 해당 기기에만 사용하세요. `firmware/partitions.csv`는 앱 크기 확인용입니다. 출고 파티션 표를 이 파일로 덮어쓰면 안 됩니다.

## Generated assets · 화면 리소스

The repository includes the two generated assets needed for a clean build. If changing the on-screen strings, place the [Noto Sans KR variable TTF](https://github.com/google/fonts/tree/main/ofl/notosanskr) at `.tools/NotoSansKR.ttf` and regenerate the glyphs with Pillow. Keep [the OFL notice](NotoSansKR-OFL.txt) with the derived data. The orb texture is generated by the included C source.

렌더링에 필요한 글꼴과 구체 데이터는 이미 포함돼 있습니다. 화면 문구를 바꿀 때는 가변 글꼴과 Pillow를 준비해 글리프를 다시 생성할 수 있습니다.

```sh
python firmware/make_font.py
cc -O2 scripts/orb.c -lm -o .tools/generate-orb
.tools/generate-orb > main/orb.bin
```
