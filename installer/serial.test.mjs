// SPDX-License-Identifier: Apache-2.0
// Run after npm run build. Only the Web Serial device is simulated.
import assert from "node:assert/strict";
import {createHash} from "node:crypto";
import {readFileSync} from "node:fs";
import test from "node:test";
import {runInNewContext} from "node:vm";
import {inflateSync} from "node:zlib";

const SIZE = 16 << 20, APP = 0x20000, SECTOR = 4096;
const read = name => readFileSync(new URL(name, import.meta.url));
const firmware = read("../firmware/build/jc_p4_live.bin");
const padded = Math.ceil(firmware.length / SECTOR) * SECTOR;
const md5 = bytes => createHash("md5").update(bytes).digest();

function packagedInstaller(port) {
  const html = read("dist/install.html").toString("utf8");
  const scripts = [...html.matchAll(/<script\b[^>]*>([\s\S]*?)<\/script>/g)];
  assert.equal(scripts.length, 3);
  const document = {
    documentElement: {lang: "en"},
    getElementById(id) {
      assert.equal(id, "firmware");
      return {textContent: scripts[0][1]};
    },
  };
  const serial = {async requestPort({filters}) {
    assert.equal(JSON.stringify(filters), JSON.stringify([port.getInfo()]));
    return port;
  }};
  const context = {atob, Blob, crypto, TextDecoder, TextEncoder, setTimeout, clearTimeout,
    navigator: {serial}, document};
  context.window = context;
  runInNewContext(scripts[1][1], context, {filename: "install.html"});
  return context.live;
}

function factoryImage() {
  const raw = Buffer.alloc(SIZE, 255);
  // Include both escaped SLIP bytes in the app slot and the preserved tail.
  raw.fill(Buffer.from([0xc0, 0xdb, 0x55, 0x11]), APP, 0x800000);
  for (const address of [0x2000, APP]) {
    raw[address] = 0xe9;
    raw.writeUInt16LE(18, address + 12);
    raw.write("factory\0", address + 80);
  }
  const table = raw.subarray(0x8000, 0x9000);
  const partitions = [
    [1, 2, 0xb000, 0x6000], [1, 1, 0x11000, SECTOR],
    [0, 0, APP, 7 << 20], [1, 0x82, 0x720000, 0x600000],
  ];
  partitions.forEach(([type, sub, start, size], i) => {
    const offset = i * 32;
    table.set([0xaa, 0x50, type, sub], offset);
    table.writeUInt32LE(start, offset + 4);
    table.writeUInt32LE(size, offset + 8);
    table.writeUInt32LE(0, offset + 28);
  });
  table.writeUInt16LE(0xebeb, 128);
  table.set(md5(table.subarray(0, 128)), 144);
  return raw;
}

function decodeFrame(bytes) {
  assert.equal(bytes[0], 0xc0);
  assert.equal(bytes.at(-1), 0xc0);
  const packet = Buffer.alloc(bytes.length);
  let length = 0;
  for (let i = 1; i < bytes.length - 1; i++) {
    let b = bytes[i];
    if (b === 0xdb) {
      b = bytes[++i];
      assert.ok(b === 0xdc || b === 0xdd);
      b = b === 0xdc ? 0xc0 : 0xdb;
    }
    packet[length++] = b;
  }
  return packet.subarray(0, length);
}

// The simulated ROM and RAM stub respond only to the commands used here.
// Register writes stand in for hardware, but compressed flash writes are applied.
class SerialPort {
  flash = factoryImage();
  checks = [];
  blocks = [];
  signals = [];
  readBytes = 0;
  getInfo() { return {usbVendorId: 0x303a, usbProductId: 0x1001}; }
  async setSignals({requestToSend}) {
    if (requestToSend !== undefined) this.signals.push(requestToSend);
  }
  async open({baudRate}) {
    assert.equal(baudRate, 115200);
    this.readable = new ReadableStream({start: controller => { this.input = controller; }});
    this.writable = new WritableStream({write: bytes => {
      try { this.handle(decodeFrame(bytes)); }
      catch (error) { this.protocolError = error; throw error; }
    }});
  }
  async close() {
    assert.ok(!this.readable.locked && !this.writable.locked);
    this.closed = true;
  }
  send(bytes) {
    const frame = [0xc0];
    for (const byte of bytes) {
      if (byte === 0xc0) frame.push(0xdb, 0xdc);
      else if (byte === 0xdb) frame.push(0xdb, 0xdd);
      else frame.push(byte);
    }
    frame.push(0xc0);
    this.input.enqueue(Uint8Array.from(frame));
  }
  handle(packet) {
    if (this.reading) {
      // The host acknowledges each data frame with a cumulative byte count.
      assert.equal(packet.length, 4);
      assert.equal(packet.readUInt32LE(), this.sent);
      return this.sendBlock();
    }
    const op = packet[1], data = packet.subarray(8);
    assert.equal(packet[0], 0);
    assert.equal(packet.readUInt16LE(2), data.length);
    const word = index => data.readUInt32LE(index * 4);
    const reply = (value = 0, payload = Buffer.alloc(0)) => {
      const response = Buffer.alloc(8 + payload.length + (this.stub ? 2 : 4));
      response[0] = 1;
      response[1] = op;
      response.writeUInt16LE(response.length - 8, 2);
      response.writeUInt32LE(value, 4);
      response.set(payload, 8);
      this.send(response);
    };
    switch (op) {
      case 0x08: // SYNC
        for (let i = 0; i < 8; i++) reply(0x20120707);
        return;
      case 0x14: { // GET_SECURITY_INFO
        const info = Buffer.alloc(20);
        info.writeUInt32LE(18, 12);
        return reply(0, info);
      }
      case 0x0a: // READ_REG
        return reply(({
          0x5012d04c: 0x13, // ESP32-P4 rev 1.3
          0x5012d044: 0x12345678, 0x5012d048: 0x0200, // synthetic MAC
          0x4ff3fec8: 6, // USB Serial/JTAG
          0x5008d058: 0x184068, // SPI W0 after reading flash ID
        })[word(0)] ?? 0);
      case 0x09: // WRITE_REG
      case 0x05: // MEM_BEGIN
      case 0x07: // MEM_DATA
        return reply();
      case 0x06: // MEM_END, start stub
        reply();
        this.stub = true;
        return this.send(Buffer.from("OHAI"));
      case 0x0b: // SPI_SET_PARAMS
        assert.ok(this.stub);
        assert.deepEqual([0, 1, 2, 3, 4, 5].map(word), [0, SIZE, 65536, SECTOR, 256, 0xffff]);
        this.configured = true;
        return reply();
      case 0xd2: // READ_FLASH
        assert.ok(this.configured);
        assert.equal(word(0), this.readBytes);
        this.reading = this.flash.subarray(word(0), word(0) + word(1));
        this.readBytes += this.reading.length;
        this.blockSize = word(2);
        this.sent = 0;
        reply();
        return this.sendBlock();
      case 0x13: // SPI_FLASH_MD5
        this.checks.push([word(0), word(1)]);
        return reply(0, md5(this.flash.subarray(word(0), word(0) + word(1))));
      case 0x10: // FLASH_DEFL_BEGIN
        assert.ok(this.allowWrite);
        assert.deepEqual(this.checks, [[0, SIZE], [0, SIZE]]);
        assert.equal(word(0), padded);
        assert.equal(word(3), APP);
        this.expectedBlocks = word(1);
        return reply();
      case 0x11: // FLASH_DEFL_DATA
        assert.equal(word(0), data.length - 16);
        assert.equal(word(1), this.blocks.length);
        this.blocks.push(data.subarray(16));
        return reply();
      case 0x12: { // FLASH_DEFL_END
        assert.equal(word(0), 1, "must stay in stub for verification");
        assert.equal(this.blocks.length, this.expectedBlocks);
        const payload = inflateSync(Buffer.concat(this.blocks));
        assert.equal(payload.length, padded);
        this.flash.set(payload, APP);
        return reply();
      }
      default: assert.fail("Unexpected command 0x" + op.toString(16));
    }
  }
  sendBlock() {
    if (this.sent === this.reading.length) {
      this.send(md5(this.reading));
      this.reading = null;
      return;
    }
    const chunk = Buffer.from(this.reading.subarray(this.sent, this.sent + this.blockSize));
    if (this.corruptFrame && this.sent === 0) chunk[0] ^= 1;
    this.sent += chunk.length;
    this.send(chunk);
  }
}

test("packaged USB2 backup, compressed app-only install, full flash checksum and reset", async () => {
  const port = new SerialPort();
  const installer = packagedInstaller(port);
  const expected = Buffer.from(port.flash);
  const progress = [];
  try {
    const backup = await installer.connect(percent => progress.push(percent));
    assert.equal(progress.at(-1), 100);
    assert.equal(port.readBytes, SIZE);
    assert.ok(Buffer.from(await backup.arrayBuffer()).equals(expected));
    await installer.verify(backup);
    port.allowWrite = true;
    port.signals.length = progress.length = 0;
    await installer.install(percent => progress.push(percent));
  } catch (error) {
    throw port.protocolError ?? error;
  }
  expected.set(firmware, APP);
  expected.fill(0xff, APP + firmware.length, APP + padded);
  assert.ok(port.flash.equals(expected));
  assert.deepEqual(port.checks, [[0, SIZE], [0, SIZE], [APP, padded], [0, SIZE]]);
  assert.equal(progress.at(-1), 100);
  assert.deepEqual(port.signals, [true, false]);
  assert.ok(port.closed);
});

test("packaged loader checks each read digest before requesting the next block", async () => {
  const port = new SerialPort();
  port.corruptFrame = true;
  await assert.rejects(packagedInstaller(port).connect(() => {}), /USB2/);
  assert.ifError(port.protocolError);
  assert.equal(port.readBytes, 512 * 1024);
  assert.equal(port.reading, null, "the digest was sent");
  assert.equal(port.expectedBlocks, undefined, "no write was started");
  assert.deepEqual(port.signals.slice(-2), [true, false]);
  assert.ok(port.closed);
});
