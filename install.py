"""Install or undo only the JC P4 factory application, preserving the original table."""
import argparse
import hashlib
import io
import os
import struct
import time
from contextlib import redirect_stdout
from types import SimpleNamespace
import esptool.cmds
from esptool.bin_image import LoadFirmwareImage
from device import (ROOT, SAFE, SIZE, APP, CAPACITY, SECTOR, checked_backup, compare,
                    connect, identify, need, reset, sha)

BUILD = ROOT / 'firmware/build'
CFG = 0xfe0000
CFG_BYTES = 2 * SECTOR
TABLE = 0x8000
NVS, NVS_BYTES = 0xb000, 0x6000
# Type, subtype, offset and length from the supported original board.
# The factory app is the only partition this installer can modify.
LAYOUT = (
    (1, 2, NVS, NVS_BYTES),
    (1, 1, 0x11000, SECTOR),
    (0, 0, APP, CAPACITY),
    (1, 0x82, 0x720000, 0x600000),
)


def original_layout(original):
    """Check the vendor layout locally. Never embed an owner's flash digest."""
    need(len(original) == SIZE, 'Wrong flash size')
    for offset in (0x2000, APP):
        need(original[offset] == 0xe9 and struct.unpack_from('<H', original, offset+12)[0] == 18,
             'Expected an ESP32-P4 bootloader and application')
    need(original[APP+80:APP+112].split(b'\0')[0] != b'jc_p4_live',
         'Use a backup of the original vendor application')
    need(original[CFG:CFG+CFG_BYTES] == b'\xff' * CFG_BYTES,
         'The Live settings area must be unused in the original flash')
    table = original[TABLE:TABLE+SECTOR]
    for index, expected in enumerate(LAYOUT):
        magic, kind, subtype, base, length, flags = struct.unpack_from('<2sBBII16xI',table,index*32)
        need(magic == b'\xaa\x50' and not flags and (kind,subtype,base,length)==expected,
             'Unsupported vendor partition layout')
    end = 32*len(LAYOUT)
    footer = b'\xeb\xeb' + b'\xff'*14 + hashlib.md5(table[:end]).digest()
    need(table[end:end+32] == footer, 'Unexpected additional partition or invalid checksum')
    need(table[end+32:] == b'\xff' * (SECTOR-end-32), 'Unknown partition trailer')


def checked_app():
    data = (BUILD / 'jc_p4_live.bin').read_bytes()
    img = LoadFirmwareImage('esp32p4', io.BytesIO(data))
    need((img.chip_id, img.min_rev_full, img.max_rev_full) == (18,100,199)
         and img.checksum == img.calculate_checksum() and img.append_digest
         and img.calc_digest == img.stored_digest and len(data) == img.data_length+32,
         'Not a valid P4 v1.x image')
    need(1000000 < len(data) <= CAPACITY and data[80:112].split(b'\0')[0] == b'jc_p4_live'
         and all(t in data for t in (b'P4 BOOT', b'P4 READY', b'P4 STATUS', b'P4 TEST', b'P4 LIVE')),
         'Unexpected application')
    config = (BUILD/'sdkconfig').read_text().splitlines()
    for flag in ('CONFIG_IDF_TARGET="esp32p4"', 'CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y',
                 'CONFIG_APP_BUILD_TYPE_APP_2NDBOOT=y', 'CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y',
                 'CONFIG_SPIRAM=y', 'CONFIG_ESP32P4_SELECTS_REV_LESS_V3=y',
                 '# CONFIG_SECURE_BOOT is not set', '# CONFIG_FLASH_ENCRYPTION_ENABLED is not set',
                 '# CONFIG_WIFI_RMT_NVS_ENABLED is not set', 'CONFIG_ESP_HOSTED_SDIO_GPIO_RESET_SLAVE=54'):
        need(flag in config, 'Wrong configuration: '+flag)
    print('APP_OK bytes=%d sha256=%s' % (len(data), sha(data)), flush=True)
    return data + b'\xff' * (-len(data) % SECTOR)


def record(app):
    path = SAFE / ('jc-live-' + sha(app) + '.bin')
    if not path.exists():
        with path.open('xb') as f:
            f.write(app)
            f.flush()
            os.fsync(f.fileno())
        path.chmod(0o400)
    need(not path.is_symlink() and path.is_file() and path.read_bytes() == app, 'Unexpected install record')


def snapshot(chip, original):
    raw = bytearray(original)
    # A vendor boot may change NVS. Check all other bytes against known images.
    raw[NVS:NVS+NVS_BYTES] = chip.read_flash(NVS,NVS_BYTES)
    head = chip.read_flash(APP, 128)
    initial = head == original[APP:APP+128]
    if not initial:
        need(head[80:112].split(b'\0')[0] == b'jc_p4_live', 'Unknown app. Refusing to overwrite.')
        raw[CFG:CFG+CFG_BYTES] = chip.read_flash(CFG,CFG_BYTES)
        for path in sorted(SAFE.glob('jc-live-*.bin'), key=lambda x: x.stat().st_mtime, reverse=True):
            need(path.is_file() and not path.is_symlink() and not path.stat().st_mode & 0o377,
                 'Unsafe prior app record')
            prev = path.read_bytes()
            need(path.stem == 'jc-live-'+sha(prev) and not len(prev)%SECTOR and
                 0 < len(prev) <= CAPACITY, 'Invalid prior app record')
            if head == prev[:128] and matches(chip, prev):
                raw[APP:APP+len(prev)] = prev
                break
        else:
            raise RuntimeError('Installed firmware differs from known images')
    need(compare(chip, raw), 'Unexpected change outside the recorded app/NVS, no write')
    if raw[NVS:NVS+NVS_BYTES] != original[NVS:NVS+NVS_BYTES]:
        nvs = raw[NVS:NVS+NVS_BYTES]
        p = SAFE / ('nvs-'+sha(nvs)+'.bin')
        if not p.exists():
            with p.open('xb') as f:
                f.write(nvs)
                f.flush()
                os.fsync(f.fileno())
            p.chmod(0o400)
        need(p.is_file() and not p.is_symlink() and not p.stat().st_mode & 0o377 and
             p.read_bytes() == nvs, 'Failed saving pre-install NVS')
    print('PREINSTALL_OK all 16 MiB verified, original_app=%d' % initial, flush=True)
    return raw


def matches(chip, data):
    return chip.flash_md5sum(APP,len(data)) == hashlib.md5(data).hexdigest()


def write_app(chip, data):
    need(0 < len(data) <= CAPACITY and len(data)%SECTOR == 0, 'Invalid write range')
    f=io.BytesIO(data)
    f.name='jc-p4-factory'
    args=SimpleNamespace(addr_filename=[(APP,f)], force=False, compress=True, no_compress=False,
        no_stub=False, encrypt=False, encrypt_files=None, erase_all=False, flash_size='keep',
        flash_mode='keep', flash_freq='keep', ignore_flash_encryption_efuse_setting=False)
    print(f'WRITE app only offset={APP:#x} padded={len(data)}',flush=True)
    with redirect_stdout(io.StringIO()):
        esptool.cmds.write_flash(chip,args)
    need(matches(chip,data), 'Write verification failed')


def confirm(chip, first):
    port=chip._port
    port.timeout=0.15
    deadline=time.monotonic()+40
    buf=bytearray(first)
    while time.monotonic()<deadline:
        if b'\n' not in buf:
            buf.extend(port.read(max(1,min(port.in_waiting,1024))))
            need(len(buf)<32768, 'Unexpected console data')
            continue
        line, _, tail=buf.partition(b'\n')
        buf[:]=tail
        s=line.decode('ascii','replace').strip()
        if s.startswith(('P4 BOOT ', 'P4 PANEL ', 'P4 TOUCH ', 'P4 DISPLAY ', 'P4 UI ', 'P4 BUS ', 'P4 READY ', 'P4 STATUS ', 'Guru Meditation', 'assert failed:', 'abort()')):
            print(s[:220],flush=True)
            if s.startswith(('Guru Meditation','assert failed:', 'abort()')):
                raise RuntimeError('Firmware startup failed')
            if s.startswith('P4 STATUS '):
                need('version=1 sdk=1 radio=1' in s and 'psram=33554432' in s, 'Review SDK/radio status')
                need('lcd=1 touch=1' in s, 'Review display and touch status')
                return
        if 'HP_SYS_HP_WDT_RESET' in s:
            raise RuntimeError('Boot watchdog')
    raise RuntimeError('No application status after install')


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('preflight','install','restore-app'))
    args=parser.parse_args()
    meta,original=checked_backup()
    original_layout(original)
    restore=args.action=='restore-app'
    app=None if restore else checked_app()
    if args.action=='preflight': return
    print('This operation writes the factory application and reboots the board.')
    print('Only proceed with the JC-ESP32P4-M3-DEV, an idle board and a verified private backup.')
    need(input('Type JC-ESP32P4-M3-DEV to continue: ').strip() == 'JC-ESP32P4-M3-DEV',
         'Cancelled')
    with connect(identify(),meta['mac']) as chip:
        writing=False
        try:
            raw=snapshot(chip,original)
            # Reconstitute any old app suffix on update. The saved image exactly
            # identifies all sectors touched by the previous installation.
            n=CAPACITY
            while n and raw[APP+n-SECTOR:APP+n]==original[APP+n-SECTOR:APP+n]:
                n-=SECTOR
            if restore:
                need(raw[CFG:CFG+CFG_BYTES] == b'\xff' * CFG_BYTES,
                     'Clear saved Live credentials first with python3 control.py forget')
                payload=original[APP:APP+n]
            else:
                record(app)
                payload=app+original[APP+len(app):APP+n]
            if raw[APP:APP+len(payload)]!=payload:
                writing=True
                write_app(chip,payload)
                raw[APP:APP+len(payload)]=payload
                need(compare(chip,raw),'Post-install full flash mismatch')
            print('VERIFIED all 16 MiB; bootloader/table/NVS/storage unchanged',flush=True)
        except BaseException:
            if not writing: reset(chip)
            raise
        first=reset(chip)
        if not restore: confirm(chip,first)


if __name__=='__main__':
    main()
