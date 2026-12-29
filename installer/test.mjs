// SPDX-License-Identifier: Apache-2.0
// Synthetic flash and mocked device. No port is requested.
import test from "node:test";
import assert from "node:assert/strict";
import {createHash} from "node:crypto";
import {readFileSync} from "node:fs";
import {createInstaller, checkLayout} from "./flash.mjs";

globalThis.document = {documentElement: {lang: "en"}};
const hash = (data, type = "sha256") => createHash(type).update(data).digest();
const firmware = new Uint8Array(readFileSync(new URL("../firmware/build/jc_p4_live.bin", import.meta.url)));
const digest = hash(firmware).toString("hex");
const APP = 0x20000, SIZE = 16 << 20;
const noop = () => {};

function fixture() {
  const raw = Buffer.alloc(SIZE, 255);
  for (const base of [0x2000, APP]) {
    raw[base] = 0xe9;
    raw.writeUInt16LE(18, base + 12);
  }
  raw.write("vendor\0", APP + 80);
  const table = raw.subarray(0x8000, 0x9000);
  const entries = [[1, 2, 0xb000, 0x6000], [1, 1, 0x11000, 0x1000],
    [0, 0, APP, 7 << 20], [1, 0x82, 0x720000, 6 << 20]];
  entries.forEach(([a,b,c,d], i) => {
    const at = i * 32;
    table.set([0xaa, 0x50, a, b], at);
    table.writeUInt32LE(c, at+4);
    table.writeUInt32LE(d, at+8);
    table.writeUInt32LE(0, at+28);
  });
  table.fill(0xeb, 128, 130);
  table.set(hash(table.subarray(0, 128), "md5"), 144);
  return raw;
}

function board(app = firmware) {
  const raw = fixture();
  const info = {chipId: 18, flashCryptCnt: 0,
    parsedFlags: {SECURE_DOWNLOAD_ENABLE: false, SECURE_BOOT_EN: false}};
  const chip = {
    CHIP_NAME: "ESP32-P4", getChipRevision: async () => 103, postConnect: async () => {},
    getSecureBootEnabled: async () => false, readMac: async () => [1,2,3,4,5,6].map(x=>"0"+x).join(":"),
    EFUSE_SPI_BOOT_CRYPT_CNT_MASK: 7 << 18, EFUSE_SPI_BOOT_CRYPT_CNT_REG: 0x5012d034,
  };
  const loader = {
    chip, writes: [], disconnects: 0, resets: 0, IS_STUB: true,
    detectChip: async () => {}, getSecurityInfo: async () => info, readReg: async () => 0,
    runStub: async () => {}, readFlashId: async () => 0x184068,
    checkCommand: async (_, op, data) => {
      assert.equal(op, 0x0b);
      assert.equal(Buffer.from(data).readUInt32LE(4), SIZE);
    },
    readFlash: async (pos, size) => raw.slice(pos, pos+size),
    flashMd5sum: async (pos, size) => hash(raw.slice(pos, pos+size), "md5").toString("hex"),
    writeFlash: async opts => {
      loader.writes.push(opts);
      for (const {address, data} of opts.fileArray) raw.set(data, address);
    },
    transport: {disconnect: async () => { loader.disconnects++; }},
    after: async () => { loader.resets++; },
  };
  const live = createInstaller(async () => loader, app, digest);
  return {live, raw, info, loader, chip};
}

test("only the sector-aligned app changes after the saved copy is checked", async () => {
  const {live, raw, loader} = board();
  const orig = Buffer.from(raw);
  const backup = await live.connect(noop);
  assert.deepEqual(Buffer.from(await backup.arrayBuffer()), orig);
  await assert.rejects(live.install(noop));
  assert.equal(loader.writes.length, 0);
  await live.verify(backup);
  await live.install(noop);
  assert.equal(loader.writes.length, 1);
  const opts = loader.writes[0];
  assert.equal(opts.eraseAll, false);
  assert.equal(opts.fileArray.length, 1);
  assert.equal(opts.fileArray[0].address, APP);
  assert.equal(opts.fileArray[0].data.length, Math.ceil(firmware.length/4096)*4096);
  orig.fill(255, APP, APP + opts.fileArray[0].data.length);
  orig.set(firmware, APP);
  assert.deepEqual(raw, orig);
  assert.equal(loader.resets, 1);
  assert.equal(loader.disconnects, 1);
  await assert.rejects(live.install(noop));
});

test("reject unknown layout, damaged table, used settings sectors and prior install", () => {
  const raw = fixture();
  for (const pos of [0x2000, APP+12, 0x8004, 0x8090, 0x80a0, 0xfe0000, 0xfe1fff]) {
    raw[pos] ^= 1;
    assert.throws(() => checkLayout(raw));
    raw[pos] ^= 1;
  }
  raw.write("jc_p4_live\0", APP+80);
  assert.throws(() => checkLayout(raw), /already/);
});

test("fail closed on chip, security, flash or transfer mismatch", async () => {
  for (const alter of [
    x => x.info.chipId = 9,
    x => x.chip.getChipRevision = async () => 300,
    x => x.info.parsedFlags.SECURE_BOOT_EN = true,
    x => x.info.parsedFlags.SECURE_DOWNLOAD_ENABLE = true,
    x => x.info.flashCryptCnt = 1,
    x => x.loader.readReg = async () => 1 << 18,
    x => x.loader.readFlashId = async () => 0,
    x => x.loader.readFlash = async () => new Uint8Array(4),
    x => x.loader.flashMd5sum = async () => "wrong",
  ]) {
    const x = board();
    alter(x);
    await assert.rejects(x.live.connect(noop));
    assert.equal(x.loader.writes.length, 0);
    assert.equal(x.loader.disconnects, 1);
  }
});

test("reject a corrupted installer or backup without writing", async () => {
  const changed = firmware.slice();
  changed[512] ^= 1;
  const bad = board(changed);
  await assert.rejects(bad.live.connect(noop), /Firmware/);
  const {live, raw, loader} = board();
  await live.connect(noop);
  raw[0x5200] ^= 1;
  await assert.rejects(live.verify(new Blob([raw])), /backup/);
  await assert.rejects(live.install(noop));
  assert.equal(loader.writes.length, 0);
});

test("disconnect, swapped device and out-of-band flash changes prevent a write", async () => {
  for (const alter of [x => x.live.close(), x => x.raw[0xb200] ^= 1,
    x => x.chip.readMac = async () => "other"]) {
    const x = board();
    await x.live.verify(await x.live.connect(noop));
    await alter(x);
    await assert.rejects(x.live.install(noop));
    assert.equal(x.loader.writes.length, 0);
    assert.equal(x.loader.disconnects, 1);
  }
});

test("failed post-write verification never reports success or reboots", async () => {
  const {live, loader, raw} = board();
  await live.verify(await live.connect(noop));
  loader.writeFlash = async () => { raw[0x2000] ^= 1; };
  await assert.rejects(live.install(noop), /recovery/);
  assert.equal(loader.resets, 0);
  assert.equal(loader.disconnects, 1);
});
