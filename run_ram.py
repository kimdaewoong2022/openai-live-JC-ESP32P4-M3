"""Load a verified local P4 diagnostic into volatile memory and reset afterwards."""
import argparse
import re
import time
from pathlib import Path

import esptool
from esptool.bin_image import LoadFirmwareImage
from serial.tools import list_ports
from device import identify

ROOT = Path(__file__).resolve().parent
# ESP-IDF 5.5.6, esp32p4/memory.ld.in, v1.x with 256 KiB L2 cache.
RAM = ((0x30100000, 0x30102000), (0x4FF00000, 0x4FF2CBD0), (0x4FF40000, 0x4FF80000))


def validate(probe):
    path = ROOT / f"build-{probe}" / "p4_probe.bin"
    if not path.is_file() or not path.resolve().is_relative_to(ROOT):
        raise SystemExit("Build the selected diagnostic first")
    image = LoadFirmwareImage("esp32p4", str(path))
    if ((image.chip_id, image.min_rev_full, image.max_rev_full) != (18, 100, 199)
            or image.checksum != image.calculate_checksum()
            or not image.append_digest or image.calc_digest != image.stored_digest):
        raise SystemExit("Invalid P4 diagnostic image or revision")
    for seg in image.segments:
        if not any(lo <= seg.addr < seg.addr + len(seg.data) <= hi for lo, hi in RAM):
            raise SystemExit("Non-RAM segment refused")
    if not (0x4FF00000 <= image.entrypoint < 0x4FF2CBD0
            and ("P4_" + probe.upper() + " ").encode() in path.read_bytes()):
        raise SystemExit("Unexpected P4 entry point or probe")
    return path


def reference_signal():
    # Only synthesize the test signal. This process never opens a microphone.
    import math
    import struct
    import subprocess
    import tempfile
    import wave
    with tempfile.NamedTemporaryFile(suffix=".wav") as tmp:
        rate = 24000
        length = int(0.36 * rate)
        with wave.open(tmp.name, "wb") as out:
            out.setparams((1, 2, rate, 0, "NONE", "NONE"))
            for frequency in (1200, 1800, 1200):
                out.writeframes(b"".join(
                    struct.pack("<h", int(3800 * min(1, i / 480, (length-i) / 480)
                                          * math.sin(math.tau * i * frequency / rate)))
                    for i in range(length)))
        print("MAC reference_Hz=1200,1800,1200")
        subprocess.run(["/usr/bin/afplay", tmp.name], check=True, timeout=4)


def collect(port, probe, reference):
    port.timeout = 0.25
    deadline = time.monotonic() + 20
    started = False
    result = "LIVE_" + probe.upper()
    while time.monotonic() < deadline:
        line = port.readline(512).decode("ascii", "replace").strip()
        if line.startswith("P4_" + probe.upper() + " "):
            started = True
        if line.startswith(("Guru Meditation", "assert failed:", "Stack canary", "abort()", "MEPC ")):
            print(line[:160])
            return False
        if started and line:
            print(line, flush=True)
            if reference and line == "REFERENCE_WINDOW":
                reference_signal()
            if line in (result + "_PASS", result + "_FAIL"):
                return line.endswith("_PASS")
    raise SystemExit("Timed out waiting for the RAM diagnostic")


def reset_and_check(chip):
    chip.hard_reset()
    port = chip._port
    port.timeout = 3
    boot = port.read(32768)
    flash, entry = b"SPI_FAST_FLASH_BOOT" in boot, b"entry 0x" in boot
    events = re.findall(rb"HP_SYS_HP_WDT_RESET|invalid header|Invalid header|invalid magic|flash read err|Invalid chip|wrong chip|invalid segment", boot)
    entries = re.findall(rb"^entry (0x[0-9A-Fa-f]+)", boot, re.M)
    if entries:
        print("ROM entry", entries[0].decode())
    if events:
        print("ROM errors:", {x.decode(): events.count(x) for x in sorted(set(events))})
    print(f"RESET flash_boot={flash} entry={entry}")
    # Never print or retain installed application logs or any credentials.
    size = re.search(rb"Found (\d+)MB PSRAM", boot)
    if size:
        print("BOOT psram_MB=" + size[1].decode())
    for label, marker in (("app", b"Loaded app from partition"), ("main", b"Calling app_main"),
                          ("psram_test", b"SPI SRAM memory test OK")):
        if marker in boot:
            print(f"BOOT {label}=yes")
    # The boot console may also identify the carrier or companion chip.
    # Report fixed markers only, never text supplied by the installed app.
    for marker in (b"JC-ESP32P4-M3-DEV", b"ESP32-C6", b"ESP32C6", b"ESP-Hosted",
                   b"ESP_HOSTED", b"SDIO slave", b"ES8311", b"IP101"):
        if marker.lower() in boot.lower():
            print("BOOT mentions", marker.decode())
    return flash and entry and not events


def recover_usb(usb):
    # On this revision a USB-only reset after pure RAM code can leave the
    # flash boot stuck before ROM entry. A full reset re-enumerates USB.
    print("Retrying with a full chip reset")
    with esptool.detect_chip(port=usb.device, connect_attempts=3) as chip:
        if chip.CHIP_NAME != "ESP32-P4" or bytes(chip.read_mac()).hex(":") != usb.serial_number.lower():
            raise SystemExit("Device changed")
        chip.watchdog_reset()
    time.sleep(1.5)
    for _ in range(30):
        match = next((p for p in list_ports.comports() if p.serial_number == usb.serial_number
                      and (p.vid, p.pid) == (usb.vid, usb.pid)), None)
        if match:
            with esptool.detect_chip(port=match.device, connect_attempts=3) as chip:
                if chip.CHIP_NAME != "ESP32-P4" or bytes(chip.read_mac()).hex(":") != usb.serial_number.lower():
                    raise SystemExit("Device changed")
                return reset_and_check(chip)
        time.sleep(0.2)
    return False


def inspect_headers(chip):
    import struct
    chip.flash_spi_attach(0)
    print(f"JEDEC=0x{chip.flash_id():06x}")
    header = chip.read_flash(0x2000, 24)
    print(f"bootloader magic=0x{header[0]:02x} target={int.from_bytes(header[12:14], 'little')}")
    # Restrict output to partition metadata. Never touch data partitions.
    for i in range(32):
        ent = chip.read_flash(0x8000 + i * 32, 32)
        if ent[:2] != b"\xaa\x50":
            break
        typ, sub, offset, size = struct.unpack_from("<BBII", ent, 2)
        if typ == 0 and 0x10000 <= offset <= 0x1000000 - size and offset % 65536 == 0:
            h = chip.read_flash(offset, 24)
            print(f"app subtype=0x{sub:x} offset=0x{offset:x} bytes={size} magic=0x{h[0]:02x}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", help="Optional USB2 device path, checked against the local backup")
    parser.add_argument("--probe", choices=("core", "audio", "headers"), default="core")
    parser.add_argument("--mac-reference", action="store_true", help="play a quiet reference on macOS during audio probe")
    args = parser.parse_args()
    if args.mac_reference and args.probe != "audio":
        parser.error("--mac-reference requires --probe audio")
    enrolled = identify()
    if args.port and args.port != enrolled:
        parser.error("USB2 device does not match backup")
    args.port = enrolled
    path = validate(args.probe) if args.probe != "headers" else None
    usb = next((p for p in list_ports.comports() if p.device == args.port), None)
    if not usb or (usb.vid, usb.pid) != (0x303A, 0x1001) or not usb.serial_number:
        raise SystemExit("Expected Espressif USB Serial/JTAG")
    if not esptool.__version__.startswith("4.14."):
        raise SystemExit("Use the project's esptool 4.14 environment")
    with esptool.detect_chip(port=args.port, connect_attempts=3) as chip:
        verified = False
        try:
            if (chip.CHIP_NAME != "ESP32-P4" or chip.secure_download_mode or chip.IS_STUB
                    or chip.get_chip_revision() != 103
                    or chip.get_secure_boot_enabled() or chip.get_flash_encryption_enabled()
                    or bytes(chip.read_mac()).hex(":") != usb.serial_number.lower()):
                raise SystemExit("Unexpected chip, device or boot mode")
            verified = True
            print(chip.get_chip_description())
            if path is None:
                inspect_headers(chip)
                passed = True
            else:
                esptool.load_ram(chip, argparse.Namespace(filename=str(path)))
                passed = collect(chip._port, args.probe, args.mac_reference)
        finally:
            restored = reset_and_check(chip)
            if verified and not restored:
                chip._port.close()
                restored = recover_usb(usb)
    return 0 if passed and restored else 1


if __name__ == "__main__":
    raise SystemExit(main())
