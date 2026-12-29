#!/usr/bin/env python3
"""Build the release files from a clean firmware build and the offline installer."""
import base64
import hashlib
from pathlib import Path
import re
import sys
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
import install

DIST = ROOT / "installer/dist"
VERSION = "1.5.0"
NAME = "OpenAI-Live-JC-ESP32P4-M3-v" + VERSION


def scan(data):
    # The mbedTLS parser includes bare PEM labels, without any key data.
    patterns = [
        rb"/(?:Users|home|private|tmp)/",
        rb"(?i)\bsk-(?:proj-|admin-|svcacct-)?[A-Za-z0-9_-]{16,}",
        rb"(?:gh[pousr]_|github_pat_)[A-Za-z0-9_]{16,}",
        rb"(?i)\bBearer +[A-Za-z0-9._~+/-]{20,}",
        rb"-----BEGIN [^-\x00\n]*PRIVATE KEY-----\s+[A-Za-z0-9+/=]{16,}",
        rb"""(?i)\b(?:ssid|api_key|wifi_pass|password|passwd|openai_api_key)\s*[:=]\s*["'][^'"\n]{6,}["']""",
    ]
    if any(re.search(pattern, data) for pattern in patterns):
        raise SystemExit("Review potentially private data in release inputs.")


def main():
    install.checked_app()
    app = (install.BUILD / "jc_p4_live.bin").read_bytes()
    if app[48:80].split(b"\0")[0].decode("ascii") != VERSION:
        raise SystemExit("Update the package and installer version first.")
    html = (DIST / "install.html").read_bytes()
    embedded = re.findall(rb'<script id="firmware" type="application/octet-stream">([^<]+)</script>', html)
    if embedded != [base64.b64encode(app)] or hashlib.sha256(app).hexdigest().encode() not in html:
        raise SystemExit("Build the offline installer with this exact firmware first.")
    notices = DIST / "THIRD-PARTY-NOTICES.txt"
    text = notices.read_bytes()
    extra = (DIST / "installer-notices.txt").read_bytes()
    if b"Espressif Modified MIT" not in text or b"@espressif/esptool-js" not in extra:
        raise SystemExit("Missing license notices.")
    for data in [app, html, text, extra]:
        scan(data)
    binary = DIST / (NAME + ".bin")
    binary.write_bytes(app)
    archive = DIST / (NAME + "-installer.zip")
    with ZipFile(archive, "w") as out:
        for name, data in [("install.html", html), (notices.name, text), ("installer-notices.txt", extra)]:
            info = ZipInfo(name)
            info.external_attr = 0o100644 << 16
            info.create_system = 3
            out.writestr(info, data, compress_type=ZIP_DEFLATED, compresslevel=9)
    with ZipFile(archive) as check:
        if check.testzip() is not None or check.read("install.html") != html:
            raise SystemExit("Installer ZIP validation failed.")
    with (DIST / "SHA256SUMS.txt").open("wb") as out:
        for path in (binary, archive, notices):
            checksum = hashlib.sha256(path.read_bytes()).hexdigest()
            out.write(f"{checksum}  {path.name}\n".encode("ascii"))
            print(checksum, path.name)


if __name__ == "__main__":
    main()
