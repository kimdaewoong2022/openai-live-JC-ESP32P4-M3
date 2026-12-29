"""Enroll a single USB2 board by making a private, write-once flash backup."""
import esptool
from serial.tools import list_ports
from pathlib import Path
from contextlib import contextmanager
import hashlib
import json
import os
import re
import time

ROOT = Path(__file__).resolve().parent
SAFE = ROOT/'backups'
IMAGE = SAFE/'before-live.bin'
INFO = IMAGE.with_suffix('.json')
SIZE = 16*1024*1024
SECTOR = 4096
APP, CAPACITY = 0x20000, 7 << 20
JEDEC = 0x184068
USB_ID = (0x303a, 0x1001)


def need(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def attached():
    ports = [p for p in list_ports.comports() if (p.vid, p.pid) == USB_ID]
    need(len(ports) == 1, 'Connect exactly one compatible native USB Serial/JTAG device on USB2')
    usb = ports[0]
    need(re.fullmatch(r'(?:[0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}', usb.serial_number or ''),
         'Missing or malformed USB Serial/JTAG identifier')
    return usb.device, usb.serial_number.lower()


def identify():
    """Never bind a setup, test or installation to an unregistered USB device."""
    meta, _ = checked_backup()
    port, mac = attached()
    need(mac == meta['mac'], 'USB device differs from the local backup')
    return port


@contextmanager
def connect(port, mac):
    need(esptool.__version__.startswith('4.14.'), 'Expected esptool 4.14')
    need(attached() == (port, mac), 'USB serial mismatch')
    esptool.ESPLoader.WRITE_FLASH_ATTEMPTS = 1
    with esptool.detect_chip(port=port, connect_attempts=3) as chip:
        need(chip.CHIP_NAME=='ESP32-P4' and not chip.secure_download_mode and chip.get_chip_revision()==103,'Unexpected chip or mode')
        need(bytes(chip.read_mac()).hex(':')==mac,'Unexpected MAC')
        need(not chip.get_secure_boot_enabled() and not chip.get_flash_encryption_enabled(),'Protected device')
        stub=chip if chip.IS_STUB else chip.run_stub()
        need(stub.IS_STUB and stub.flash_id()==JEDEC and esptool.detect_flash_size(stub)=='16MB','Unexpected flash')
        stub.flash_set_parameters(SIZE)
        print(chip.get_chip_description(), 'JEDEC=%06x' % stub.flash_id(), 'size=16MiB; identity OK', flush=True)
        yield stub


def read_all(chip):
    raw=bytearray()
    block=512*1024
    for ofs in range(0,SIZE,block):
        digest = chip.flash_md5sum(ofs,block)
        data = chip.read_flash(ofs,block)
        need(hashlib.md5(data).hexdigest()==digest,'Block mismatch')
        raw.extend(data)
        print('Verified %.2f MiB' % (len(raw)/(1<<20)),flush=True)
    need(len(raw)==SIZE,'Incomplete read')
    return bytes(raw)


def compare(chip, raw):
    # Whole-chip comparison before leaving download mode.
    return chip.flash_md5sum(0,SIZE).lower()==hashlib.md5(raw).hexdigest()


def reset(chip):
    chip.hard_reset()
    chip._port.timeout=0.25
    data=b''
    deadline=time.monotonic()+3
    while time.monotonic()<deadline:
        data += chip._port.read(512)
        if b'entry 0x' in data:
            break
    print('Flash boot marker:', b'SPI_FAST_FLASH_BOOT' in data, 'entry marker:', b'entry 0x' in data,flush=True)
    return data


def safe_dir():
    os.umask(0o077)
    need(SAFE.is_dir() and not SAFE.is_symlink() and not SAFE.stat().st_mode & 0o077,
         'Run python3 device.py backup first. The private backups directory needs mode 0700.')


def checked_backup():
    safe_dir()
    for p in (IMAGE, INFO):
        need(p.is_file() and not p.is_symlink() and not p.stat().st_mode & 0o377,
             'Insecure or missing backup file. Require mode 0400.')
    meta = json.loads(INFO.read_text())
    raw = IMAGE.read_bytes()
    need(len(raw)==SIZE==meta['size'] and sha(raw)==meta['sha256'] and meta['chip']=='esp32p4'
         and meta['jedec']==JEDEC and re.fullmatch(r'(?:[0-9a-f]{2}:){5}[0-9a-f]{2}',meta['mac']),
         'Invalid backup or missing enrollment information')
    return meta,raw


def backup(port,mac):
    safe_dir()
    need(not os.path.lexists(IMAGE) and not os.path.lexists(INFO),'Backup already exists')
    with connect(port,mac) as chip:
        try:
            raw=read_all(chip)
            need(raw[0x2000]==0xe9 and int.from_bytes(raw[0x200c:0x200e],"little")==18 and raw[APP]==0xe9 and int.from_bytes(raw[APP+12:APP+14],"little")==18,"Unexpected flash layout")
            need(compare(chip,raw),'Device vs host digest mismatch')
            meta=dict(mac=mac,chip='esp32p4',size=SIZE,jedec=chip.flash_id(),sha256=sha(raw))
            for p,data in [(IMAGE,raw),(INFO,(json.dumps(meta,indent=2)+'\n').encode())]:
                with p.open('xb') as out:
                    out.write(data)
                    out.flush()
                    os.fsync(out.fileno())
                p.chmod(0o400)
            need(checked_backup()[1]==raw,'Backup read-back mismatch')
            print('BACKUP_OK size=%d. Keep backups/ private and preserve it for updates.' % SIZE, flush=True)
        finally:
            reset(chip)


if __name__=='__main__':
    import argparse
    parser=argparse.ArgumentParser()
    parser.add_argument('action', choices=['backup','verify','port'])
    args=parser.parse_args()
    if args.action=='backup':
        print('This reads the entire device, including any saved secrets. Do not share backups/.')
        port, mac = attached()
        SAFE.mkdir(mode=0o700,exist_ok=True)
        backup(port,mac)
    elif args.action=='verify':
        checked_backup()
        print('SHA-256 OK')
    else:
        print(identify())
