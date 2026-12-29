#!/usr/bin/env python3
"""After firmware/build.sh, run python3 scripts/firmware_notices.py OUTPUT_DIR."""
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "firmware/build"
SDK = ROOT / "vendor/openai-live-esp32"
PEER = SDK / "packages/peer"
COMPONENTS = ROOT / ".tools/components"


def read(path):
    return path.read_text(encoding="utf-8").strip()


def upstream(path, digest):
    """The codec archive and IDF's TLSF fork omit the full upstream texts."""
    url = "https://raw.githubusercontent.com/" + path
    data = subprocess.check_output(["curl", "-q", "-fsS", "--max-time", "30", "--retry", "2", url])
    if hashlib.sha256(data).hexdigest() != digest:
        raise SystemExit(f"Unexpected license content from {url}")
    return data.decode("utf-8").replace("\r\n", "\n").strip()


def source_notices(link_map):
    # Include additional BSD/MIT notices from linked objects, e.g. usrsctp,
    # lwIP and TinyUSB. Never copy build paths or compiler arguments.
    linked = set(re.findall(r"^esp-idf/\S+/lib(\w+)\.a\(([^)\n]+)\)$", link_map, re.M))
    for unit in json.loads(read(BUILD / "compile_commands.json")):
        obj = Path(unit["output"])
        match = re.search(r"/CMakeFiles/(?:__idf_)?(\w+)\.dir/", obj.as_posix())
        if not match or (match[1], obj.name) not in linked:
            continue
        if match[1] not in {"lwip", "sdmmc", "espressif__tinyusb", "live_srtp", "live_usrsctp"}:
            continue
        for comment in re.findall(r"/\*.*?\*/", read(Path(unit["file"])), re.S):
            if "Copyright" in comment and re.search(r"Redistribution and use|Permission (?:is|to)", comment):
                yield match[1], comment


def main(output):
    project = json.loads(read(BUILD / "project_description.json"))
    if project["target"] != "esp32p4" or project["git_revision"] != "v5.5.6":
        raise SystemExit("Review notices for this target and ESP-IDF version first.")
    idf = Path(project["idf_path"])
    link_map = read(BUILD / "jc_p4_live.map")
    notices = {}

    def include(name, text):
        notices.setdefault(text, set()).add(name)

    include("Project NOTICE", read(ROOT / "NOTICE"))
    include("OpenAI Live SDK for ESP32", read(SDK / "NOTICE"))
    include("OpenAI Live portable peer", read(PEER / "NOTICE"))
    for name, path in [
        ("Project", ROOT), ("OpenAI Live SDK", SDK), ("Portable peer", PEER),
        ("ESP-IDF v5.5.6, Copyright (C) 2015-2023 Espressif Systems", idf),
    ]:
        include(name, read(path / "LICENSE"))
    include("libpeer", read(PEER / "LICENSE.libpeer"))
    for name in ("libsrtp", "usrsctp", "mbedtls"):
        include(name, read(PEER / "licenses" / ("LICENSE." + name)))
    include("Noto Sans KR, JP and SC", read(ROOT / "docs/NotoSansKR-OFL.txt"))
    qr = read(ROOT / "vendor/qrcodegen/qrcodegen.c").split("*/", 1)[0]
    include("QR Code generator", qr + "*/")

    for name in ("esp_audio_codec", "esp_hosted", "esp_wifi_remote", "esp_tinyusb", "tinyusb"):
        path = COMPONENTS / ("espressif__" + name)
        version = re.search(r"^version: ([0-9.~]+)$", read(path / "idf_component.yml"), re.M)[1]
        include(f"espressif/{name} {version}", read(path / "LICENSE"))
    include("protobuf-c", read(COMPONENTS / "espressif__esp_hosted/common/protobuf-c/LICENSE"))
    for path in ("freertos/FreeRTOS-Kernel/LICENSE.md", "http_parser/LICENSE.txt",
                 "json/cJSON/LICENSE", "lwip/lwip/COPYING", "newlib/COPYING.NEWLIB"):
        include("ESP-IDF " + path, read(idf / "components" / path))

    # The Opus notice matches the authors credited by Espressif at
    # https://docs.espressif.com/projects/esp-adf/en/latest/COPYRIGHT.html
    include("Opus (esp_audio_codec)", upstream(
        "xiph/opus/v1.1/COPYING",
        "8338ce8d922bb4416ce3dd1e5680173332435e3f0755007ac7801ccd674fe682"))
    tlsf = upstream("mattconte/tlsf/deff9ab509341f264addbd3c8ada533678591905/tlsf.h",
                    "f7f73c48810ba60203095667c226e5a600a6ea0f69afba48efff6efbaa628d4f")
    include("TLSF (ESP-IDF heap)", tlsf[tlsf.index("/*"):tlsf.index("*/") + 2])
    for name, text in sorted(source_notices(link_map)):
        include(name, text)
    include("Original SDK notices (also cover examples absent from this firmware)",
            read(SDK / "THIRD_PARTY_NOTICES.md"))

    sections = ["JC-ESP32P4-M3 firmware for Espressif ESP32-P4 only.\n"
                "Keep these notices with the firmware when redistributing it."]
    for text, names in notices.items():
        sections.append("=" * 72 + "\n" + "\n".join(sorted(names)) + "\n\n" + text)
    contents = "\n\n".join(sections) + "\n"
    if re.search(r"/(?:Users|private|home|tmp)/|sk-[A-Za-z0-9_-]{20,}|BEGIN .*PRIVATE KEY", contents):
        raise SystemExit("Review potentially private content before distributing notices.")
    output.mkdir(parents=True, exist_ok=True)
    (output / "THIRD-PARTY-NOTICES.txt").write_bytes(contents.encode("utf-8"))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    main(Path(sys.argv[1]))
