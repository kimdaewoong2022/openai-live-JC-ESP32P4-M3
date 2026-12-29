# OpenAI Live for JC-ESP32P4-M3

**English** · [한국어 안내서](README.ko.md) · [Build and test notes](docs/DEVELOPMENT.md) · [Apache-2.0](LICENSE)

Choose one of five languages for the touchscreen, phone setup and voice chat on a GUITION JC-ESP32P4-M3-DEV. Follow both sides of the conversation in real time and send a summary or the full transcript to the active text field on a Mac.

**Author** [kimdaewoong2022](https://github.com/kimdaewoong2022) · **Firmware** 1.7.0 · **Built with** [OpenAI Live SDK for ESP32](https://github.com/openai/openai-live-esp32)

한국어를 포함한 5개 언어 중 하나를 선택하면 보드 화면과 휴대폰 등록 안내도 함께 바뀝니다. 대화를 마치면 USB 키보드로 요약이나 전체 대화를 입력할 수 있습니다. [한국어 설치 및 사용 방법](README.ko.md)

**[Install without development tools](#quick-install)** · [Installer ZIP](https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3/releases/download/v1.7.0/OpenAI-Live-JC-ESP32P4-M3-v1.7.0-installer.zip) · [GitHub Releases](https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3/releases/tag/v1.7.0)

## Photos of the device

<p align="center">
  <a href="docs/photos/jc-esp32p4-m3.png"><img src="docs/photos/jc-esp32p4-m3.png" width="600" alt="JC-ESP32P4-M3 running OpenAI Live, showing the home screen, the completed Korean conversation and the rear of the board"></a>
</p>

The top row shows the home screen with the external speaker on the left and a completed conversation with USB keyboard output available on the right. The bottom photo shows the back of the board. [View the full-size photo](docs/photos/jc-esp32p4-m3.png).

## Screen walkthrough

| 1 · Start a conversation | 2 · Follow the captions | 3 · Choose what to type |
|:---:|:---:|:---:|
| ![Animated home screen with volume and start controls](docs/screens/motion-home.gif) | ![Live transcript with Korean speaker labels](docs/screens/chat.png) | ![USB keyboard panel with summary and full transcript options](docs/screens/export-confirm.png) |

These are captures from the firmware renderer using synthetic dialogue and network names. The walkthrough shows the default Korean interface. [Watch the conversation animation](docs/screens/motion-chat.gif).

## Choose a language

| Language picker | English home | English settings |
|:---:|:---:|:---:|
| ![All five choices in their native scripts](docs/screens/language.png) | ![Language and Start chat on the English home screen](docs/screens/home-en.png) | ![Wi-Fi, key setup, language and audio controls in English](docs/screens/settings-en.png) |

1. On a new installation, tap the globe row **대화 언어** on the home screen, then tap **English**. The menus change immediately. Tap **Done** to return. You can also switch via **Settings → Language**. Each language keeps its own name in the list, so you can always find it again.
2. The board remembers your choice after a restart. It also uses that language for the API key page when you scan a new QR code on your phone.
3. Tap **Caption demo** for an offline sample with the microphone off. Tap **Start chat** to begin a conversation with voice and captions in the selected language. End an active conversation before changing languages.

| Home screen | Language menu → return button | Caption demo | USB keyboard test phrase |
|---|---|---|---|
| [한국어](docs/screens/home.png) (default) | 대화 언어 → 완료 | [Korean](docs/screens/preview.png) | `한글 입력 123` |
| [English](docs/screens/home-en.png) | Language → Done | [English](docs/screens/preview-en.png) | `English test 123` |
| [日本語](docs/screens/home-ja.png) | 会話の言語 → 完了 | [Japanese](docs/screens/preview-ja.png) | `日本語入力 123` |
| [简体中文](docs/screens/home-zh.png) | 对话语言 → 完成 | [Mandarin, simplified characters](docs/screens/preview-zh.png) | `中文输入 123` |
| [Español](docs/screens/home-es.png) | Idioma → Listo | [Spanish](docs/screens/preview-es.png) | `Prueba 123` |

Captions reflect the speech recognized by the service. The board does not translate speech between languages. The display covers modern Hangul, kana, common Japanese and simplified Chinese characters and accented Spanish letters. Rare characters may appear as squares. Shared Chinese and Japanese characters use Japanese glyph shapes.

## Hardware

The reference unit has an ESP32-P4 revision 1.3, 16 MiB flash, 32 MiB PSRAM, a 480 × 800 portrait display, GT911 touch, an ES8311 audio codec and an ESP32-C6 Wi-Fi companion. Connect a compatible speaker to **CN1**. The firmware uses the built-in microphone and 24 kHz mono audio.

| Connector on this board | Use |
|---|---|
| **USB2** · Serial/JTAG | Back up, install and run diagnostics. |
| **USB3** · high-speed USB | Type into the active Mac text field using USB HID. No receiver app is needed. |

Use one data cable. Move it to USB3 **before** starting a conversation if you plan to export. Disconnecting the only power source clears the in-memory transcript.

## Quick install

**[Download the v1.7.0 installer ZIP](https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3/releases/download/v1.7.0/OpenAI-Live-JC-ESP32P4-M3-v1.7.0-installer.zip)** · [Release notes and checksums](https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3/releases/tag/v1.7.0)

Use this for the first installation on a **JC-ESP32P4-M3-DEV** with the original vendor firmware, ESP32-P4 rev **1.3**, 16 MiB flash and the [supported partition layout](install.py). The ZIP includes the firmware. You only need desktop Chrome or Edge with Web Serial and a USB data cable. No terminal, Python, ESP-IDF or API key is needed to install.

1. Extract the **installer ZIP** and open `install.html` in Chrome or Edge. On the release page, choose the file ending in `-installer.zip` under **Assets**. The *Source code* downloads are for developers.
2. Close serial monitors, disconnect other ESP boards and connect this board to **USB2**. Click **Connect & back up** and select the Espressif USB Serial/JTAG port. The board will enter download mode.
3. Click **Save backup**. Store `before-live.bin` (16 MiB) in a private folder, then click **Choose saved backup** and select that same file. The installer checks the saved copy locally before it enables writing. Keep it for recovery. It can contain passwords.
4. Click **Install firmware 1.7.0**. Keep the tab open and the cable connected until **Installation complete**. The installer writes the app at `0x20000` and checks the whole flash before rebooting. If needed, press RESET once **after** verification.
5. When the home screen appears, [set up Wi-Fi and your own API key](#first-conversation). The installer works offline and never asks for credentials.

**If the port is missing**, check the cable and USB2 connector, then close other serial tools. If needed, hold BOOT, tap RESET, release BOOT and reconnect. If the board or layout check fails, stop. Do not erase the flash or change security settings. After an interrupted write, keep the original backup and seek recovery help before trying another write.

**Already running OpenAI Live?** This browser installer only handles a first installation. The developer update and restore commands require the original command-line backup directory. A browser backup is a raw flash copy and does not contain the enrollment records.

<details>
<summary>Standalone application binary and integrity checks</summary>

[Application .bin](https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3/releases/download/v1.7.0/OpenAI-Live-JC-ESP32P4-M3-v1.7.0.bin) · [SHA-256 checksums](https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3/releases/download/v1.7.0/SHA256SUMS.txt) · [Third-party notices](https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3/releases/download/v1.7.0/THIRD-PARTY-NOTICES.txt)

The binary is for the **7 MiB factory app slot at `0x20000`** on the supported layout. Never write it at `0x0`. It contains no bootloader, partition table or original vendor data. The ZIP embeds the identical binary. Compare the SHA-256 of your downloaded file against the matching line in `SHA256SUMS.txt`. The bundled audio codec is for use with Espressif products only. Keep the notices with the firmware.

</details>

## Build and install from source

Start in a shell with [ESP-IDF v5.5.6](https://github.com/espressif/esp-idf/releases/tag/v5.5.6) installed for `esp32p4` and its `export.sh` sourced. The tested environment is macOS with Git, CMake, Ninja, Python 3.12 or newer, esptool 4.14.0 and pyserial 3.5. No API key is required to compile.

```sh
git clone https://github.com/kimdaewoong2022/openai-live-JC-ESP32P4-M3.git
cd openai-live-JC-ESP32P4-M3
./scripts/prepare.sh
./firmware/build.sh
```

The first command after cloning fetches pinned dependencies. The build produces `firmware/build/jc_p4_live.bin`. Connect only the intended board via USB2 and close any serial monitor.

**Back up before writing.** The installer targets the specific factory layout checked in [install.py](install.py). It requires an original vendor image, an unprotected matching chip and flash, and unused space for two settings sectors. If a check fails, stop and review the layout. A generic `idf.py flash` or full erase could overwrite the original partition table or data.

```sh
# First installation only
python device.py backup
python device.py verify

# Validate, then write the application only
python install.py preflight
python install.py install
```

Type `JC-ESP32P4-M3-DEV` when prompted. The installer checks the full 16 MiB image and writes only within the 7 MiB app slot at `0x20000`. Keep the entire private `backups/` directory for updates and recovery. For an update, rebuild, verify the existing backup and run the two installer commands again.

Version 1.7.0 keeps saved Wi-Fi and API credentials. It uses the language saved by 1.6.0 for the menus as soon as the board boots. Upgrading from 1.5.0 defaults to Korean. After a new save, firmware 1.5.0 cannot read the updated settings format.

## First conversation

| Settings | Wi-Fi selection | Listening |
|:---:|:---:|:---:|
| ![Display settings and audio test](docs/screens/settings.png) | ![Simulated Wi-Fi list](docs/screens/wifi.png) | ![Voice activity indicator](docs/screens/listening.png) |

The screenshots show Korean. [Select English](#choose-a-language) to follow these button names.

1. Open **Settings → Wi-Fi** and join a 2.4 GHz WPA2/WPA3 personal network. Wait for **Connected**.
2. Open **Settings → OpenAI API key**. Enter your own key directly or choose **Add key by phone** on the same trusted network. The one-time QR code expires after five minutes. Compare the full SHA-256 certificate fingerprint on the phone and board before entering a key. If you cannot verify it, use direct entry. Confirm the submitted key on the board.
3. Try **Caption demo** for offline captions or **Settings → Speaker and mic test** to check the audio.
4. Tap **Start chat**, wait for **Listening** and speak. **Me** labels your words and **AI** labels replies. Scroll back through captions, adjust volume or tap **Mute mic** to mute. Tap **End chat** to finish.

A live session sends microphone audio to OpenAI and may incur API charges. You need access to the models used by the [Live configuration](firmware/main/p4_live.c). Model availability and speech recognition can affect the result.

## Type the result into a document

| After the call | Typing in progress | USB unavailable |
|:---:|:---:|:---:|
| ![Export action on an ended conversation](docs/screens/export-ready.png) | ![Progress and stop button](docs/screens/export-progress.png) | ![Disabled export button](docs/screens/export-offline.png) |

1. Before leaving the end screen, tap **Export chat**. Select **Summary** for highlights or **Full chat** for all available captions.
2. For English, Japanese, Mandarin or Spanish, select **Unicode Hex Input** on the Mac. The board uses this input method and defaults to the full transcript. In Korean, **두벌식** uses Korean two-set and spells Latin letters as Korean letter names. Choose **Unicode Hex Input** on both devices to preserve mixed text.
3. Click the intended text field, then tap **Start typing** on the board. Keep focus there until typing finishes. **Stop typing** stops future keystrokes. Retrying starts from the beginning.

The button is disabled without a connected USB3 keyboard host or captions. The board cannot see the focused app. Avoid terminals and password fields. Output is one line with ` / ` between turns and no Enter or Tab. Test first in a blank editor via [Settings → USB keyboard test](docs/screens/export-test.png). In English, expect `English test 123`. See the [language table](#choose-a-language) for the other test phrases.

### Privacy and limitations

- The [local summarizer](firmware/main/note_text.c) selects up to three representative exchanges, two decisions and two tasks from captions. It makes no extra API call. Review the full text for missed context.
- Up to 2 MiB of volatile memory holds caption fragments received before the stop request. A late final word can be absent. A warning indicates partial history. Leaving the end screen, starting another session or losing power clears the export archive.
- Wi-Fi and API credentials can persist on flash. The encryption key is stored on the same chip. Keep physical access and flash backups private. Never publish keys, personal transcripts, pairing QR codes or flash dumps. [Recovery and local tests](docs/DEVELOPMENT.md)

## Credits and licensing

This independent port uses the [OpenAI Live SDK for ESP32](https://github.com/openai/openai-live-esp32) at [4d7aacd](https://github.com/openai/openai-live-esp32/tree/4d7aacd963479d09f14b685946e8e4d0c42b8fa2). The [included subset](vendor/openai-live-esp32) contains board-specific caption, playout and transport changes. See [NOTICE](NOTICE), the [SDK notices](vendor/openai-live-esp32/NOTICE) and [third-party licenses](vendor/openai-live-esp32/THIRD_PARTY_NOTICES.md).

Original port code © 2026 kimdaewoong2022, licensed under [Apache-2.0](LICENSE). The [Noto Sans KR, JP and SC glyphs](docs/NotoSansKR-OFL.txt), [Nayuki QR generator](vendor/qrcodegen/qrcodegen.c) and other third-party works retain their own licenses.
