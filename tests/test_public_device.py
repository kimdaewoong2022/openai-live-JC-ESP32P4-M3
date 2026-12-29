"""Offline enrollment and flash guard tests. All identifiers and data are synthetic."""
from contextlib import nullcontext, redirect_stdout
import hashlib
import io
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import device
import install


def fixture():
    data = bytearray(b'\xff' * device.SIZE)
    for base in (0x2000, device.APP):
        data[base] = 0xe9
        struct.pack_into('<H', data, base+12, 18)
    table = b''.join(struct.pack('<2sBBII16sI', b'\xaa\x50', *row, b'fixture', 0)
                     for row in install.LAYOUT)
    table += b'\xeb\xeb' + b'\xff'*14 + hashlib.md5(table).digest()
    data[install.TABLE:install.TABLE+len(table)] = table
    return data


class Chip:
    def __init__(self, data):
        self.data = data

    def read_flash(self, offset, size):
        return self.data[offset:offset+size]

    def flash_md5sum(self, offset, size):
        return hashlib.md5(self.read_flash(offset, size)).hexdigest()

    def flash_id(self):
        return device.JEDEC


class BoardTests(unittest.TestCase):
    def test_single_device(self):
        port = SimpleNamespace(vid=device.USB_ID[0], pid=device.USB_ID[1],
                               serial_number=bytes(range(6)).hex(':'), device='dummy')
        for candidates in ([], [port,port]):
            with patch.object(device.list_ports, 'comports', return_value=candidates):
                with self.assertRaises(RuntimeError):
                    device.attached()
        with patch.object(device.list_ports, 'comports', return_value=[port]):
            self.assertEqual(device.attached(), ('dummy',port.serial_number))
            with patch.object(device, 'checked_backup', return_value=({'mac':'different'},None)):
                with self.assertRaises(RuntimeError):
                    device.identify()

    def test_guard_layout(self):
        original = fixture()
        install.original_layout(original)
        for offset in (0x2000, device.APP, install.TABLE+66, install.TABLE+128, install.CFG):
            original[offset] ^= 1
            with self.assertRaises(RuntimeError):
                install.original_layout(original)
            original[offset] ^= 1

    def test_write_once_backup_and_snapshot(self):
        data = fixture()
        chip = Chip(data)
        with TemporaryDirectory() as tmp, redirect_stdout(io.StringIO()):
            safe = Path(tmp)
            image = safe / 'test.bin'
            info = safe / 'test.json'
            with patch.multiple(device, SAFE=safe, IMAGE=image, INFO=info), \
                    patch.object(install, 'SAFE', safe), \
                    patch.object(device, 'connect', return_value=nullcontext(chip)), \
                    patch.object(device, 'reset'), patch.object(device.os, 'umask'):
                device.backup('fixture', bytes(range(6)).hex(':'))
                meta, raw = device.checked_backup()
                self.assertEqual(meta['sha256'], device.sha(raw))
                with self.assertRaisesRegex(RuntimeError,'already exists'):
                    device.backup('fixture', meta['mac'])
                self.assertEqual(install.snapshot(chip, raw), raw)
                data[install.CFG] = 0
                with self.assertRaisesRegex(RuntimeError,'Unexpected change'):
                    install.snapshot(chip, raw)
                image.chmod(0o600)
                with self.assertRaises(RuntimeError):
                    device.checked_backup()
                image.write_bytes(b'incomplete')
                image.chmod(0o400)
                with self.assertRaisesRegex(RuntimeError,'Invalid backup'):
                    device.checked_backup()


if __name__ == '__main__':
    unittest.main()
