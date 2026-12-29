// SPDX-License-Identifier: Apache-2.0
// First installation only. Keep these checks in sync with device.py and install.py.
import md5 from "js-md5";

const SIZE = 16 << 20, APP = 0x20000, SLOT = 7 << 20, SECTOR = 4096;
const LAYOUT = [
  [1, 2, 0xb000, 0x6000],
  [1, 1, 0x11000, SECTOR],
  [0, 0, APP, SLOT],
  [1, 0x82, 0x720000, 0x600000],
];
const message = (ko, en) => document.documentElement.lang === "ko" ? ko : en;
class Stop extends Error {}
function requireCheck(ok, ko, en) {
  if (!ok) throw new Stop(message(ko, en));
}

const hex = bytes => Array.from(bytes, x => x.toString(16).padStart(2, "0")).join("");
const erased = bytes => bytes.every(x => x === 255);
const sha = async bytes => hex(new Uint8Array(await crypto.subtle.digest("SHA-256", bytes)));
const field = (bytes, offset) => new TextDecoder().decode(bytes.subarray(offset, offset + 32)).split("\0")[0];
const p4 = (bytes, offset) => bytes[offset] === 0xe9 && bytes[offset+12] === 18 && bytes[offset+13] === 0;

export function checkLayout(raw) {
  const guard = ok => requireCheck(ok, "지원하는 출고 상태와 다릅니다. 설치를 중단했습니다.",
    "The flash layout or original firmware does not match this installer.");
  guard(raw.length === SIZE && p4(raw, 0x2000) && p4(raw, APP));
  requireCheck(field(raw, APP + 80) !== "jc_p4_live",
    "이미 OpenAI Live가 설치되어 있습니다. 이 설치기는 최초 설치용입니다.",
    "OpenAI Live is already installed. This installer is for first use only.");
  guard(erased(raw.subarray(0xfe0000, 0xfe2000)));
  const table = raw.subarray(0x8000, 0x9000);
  const view = new DataView(table.buffer, table.byteOffset, table.length);
  LAYOUT.forEach(([type, sub, start, size], i) => {
    const n = i * 32;
    guard(view.getUint16(n, true) === 0x50aa && table[n+2] === type && table[n+3] === sub &&
      view.getUint32(n+4, true) === start && view.getUint32(n+8, true) === size &&
      view.getUint32(n+28, true) === 0);
  });
  const end = LAYOUT.length * 32;
  guard(view.getUint16(end, true) === 0xebeb && erased(table.subarray(end+2, end+16)) &&
    md5(table.subarray(0, end)) === hex(table.subarray(end+16, end+32)) &&
    erased(table.subarray(end+32)));
}

async function checkImage(image, digest) {
  requireCheck(image.length > 1000000 && image.length <= SLOT && p4(image, 0) &&
    field(image, 48) === "1.5.0" && field(image, 80) === "jc_p4_live" &&
    await sha(image) === digest && await sha(image.subarray(0, -32)) === hex(image.subarray(-32)),
    "펌웨어 검증에 실패했습니다. 설치 ZIP을 다시 받으세요.",
    "Firmware validation failed. Download the installer ZIP again.");
}

async function identify(loader) {
  const chip = loader.chip;
  const info = await loader.getSecurityInfo();
  requireCheck(chip?.CHIP_NAME === "ESP32-P4" && info.chipId === 18 && !loader.secureDownloadMode &&
    info.parsedFlags.SECURE_DOWNLOAD_ENABLE === false && info.parsedFlags.SECURE_BOOT_EN === false &&
    info.flashCryptCnt === 0 && await chip.getChipRevision(loader) === 103 &&
    await chip.getSecureBootEnabled(loader) === false &&
    ((await loader.readReg(chip.EFUSE_SPI_BOOT_CRYPT_CNT_REG)) & chip.EFUSE_SPI_BOOT_CRYPT_CNT_MASK) === 0,
    "지원하지 않는 칩 또는 보안 설정입니다. 보호 설정을 변경하지 마세요.",
    "Unsupported chip or security settings. Leave device protections enabled.");
  const id = await chip.readMac(loader);
  requireCheck(/^([\da-f]{2}:){5}[\da-f]{2}$/i.test(id), "기기 확인 실패", "Device identity check failed.");
  return id;
}

async function start(loader) {
  await loader.detectChip();
  const id = await identify(loader);
  await loader.chip.postConnect(loader);
  await loader.runStub();
  requireCheck(loader.IS_STUB && await loader.readFlashId() === 0x184068,
    "지원하는 16 MiB 플래시가 아닙니다.", "Expected the supported 16 MiB flash chip.");
  // ESP_SPI_SET_PARAMS, same RAM geometry as esptool.py flash_set_parameters.
  const params = new DataView(new ArrayBuffer(24));
  [0, SIZE, 65536, SECTOR, 256, 0xffff].forEach((v, i) => params.setUint32(4*i, v, true));
  await loader.checkCommand("set SPI parameters", 0x0b, new Uint8Array(params.buffer));
  return id;
}

// MD5 is the serial stub's transfer checksum. File verification uses SHA-256.
async function compare(loader, raw) {
  requireCheck(raw.length === SIZE && await loader.flashMd5sum(0, SIZE) === md5(raw),
    "플래시 전체 검증에 실패했습니다.", "Full flash verification failed.");
}

export function createInstaller(open, firmware, digest) {
  let loader, raw, identity, state = "idle";
  async function release(reset) {
    if (loader) {
      if (reset) await loader.after("hard_reset", false).catch(() => {});
      await loader.transport.disconnect().catch(() => {});
    }
    raw?.fill(0);
    raw = loader = identity = undefined;
    state = "idle";
  }
  async function step(expected, next, job) {
    requireCheck(state === expected, "진행 순서를 확인하세요.", "Check the current installation step.");
    state = "busy";
    try {
      const result = await job();
      state = next;
      return result;
    } catch (error) {
      const interrupted = state === "writing";
      await release(!interrupted);
      if (interrupted) throw new Stop(message(
        "기록 또는 검증이 중단됐습니다. 원본 백업을 보관하고 전체 지우기 없이 복구 지원을 받으세요.",
        "Writing or verification failed. Keep the original backup and seek recovery help. Do not erase flash."));
      if (error instanceof Stop) throw error;
      throw new Stop(message("USB2 연결을 확인하고 시리얼 모니터를 닫은 뒤 다시 시도하세요.",
        "Check the USB2 connection, close serial monitors and try again."));
    }
  }
  return {
    connect: progress => step("idle", "saved", async () => {
      // Request the port synchronously in the user gesture, before any other await.
      loader = await open();
      progress(1, message("펌웨어와 보드 확인 중", "Checking firmware and board"));
      await checkImage(firmware, digest);
      identity = await start(loader);
      raw = new Uint8Array(SIZE);
      const block = 512 * 1024;
      for (let pos = 0; pos < SIZE; pos += block) {
        const part = await loader.readFlash(pos, block);
        requireCheck(part.length === block, "백업이 불완전합니다.", "Incomplete backup.");
        raw.set(part, pos);
        progress(3 + Math.floor(90 * (pos + block) / SIZE), message("원본 읽는 중", "Reading original flash"));
      }
      checkLayout(raw);
      progress(96, message("원본 확인 중", "Verifying original flash"));
      await compare(loader, raw);
      progress(100, message("백업 준비 완료", "Ready to save"));
      return new Blob([raw], {type: "application/octet-stream"});
    }),
    verify: file => step("saved", "verified", async () => {
      requireCheck(file.size === SIZE && await sha(await file.arrayBuffer()) === await sha(raw),
        "저장된 백업과 원본이 다릅니다. 기록하지 않았습니다.",
        "The saved backup differs from the board. Nothing was written.");
    }),
    install: progress => step("verified", "idle", async () => {
      progress(1, message("기기와 백업 다시 확인 중", "Rechecking the board and backup"));
      await checkImage(firmware, digest);
      requireCheck(await loader.chip.readMac(loader) === identity && await loader.readFlashId() === 0x184068,
        "기기가 변경됐습니다.", "Device changed.");
      await compare(loader, raw);
      const payload = new Uint8Array(Math.ceil(firmware.length / SECTOR) * SECTOR).fill(255);
      payload.set(firmware);
      raw.set(payload, APP);
      state = "writing";
      await loader.writeFlash({
        fileArray: [{address: APP, data: payload}], eraseAll: false, compress: true,
        flashSize: "keep", flashMode: "keep", flashFreq: "keep",
        reportProgress: (_, written, total) => progress(5 + Math.floor(85 * written / total),
          message("앱 기록 중", "Writing application")),
      });
      progress(94, message("기록 후 플래시 전체 확인 중", "Verifying the entire flash"));
      await compare(loader, raw);
      await release(true);
      progress(100, message("검증 완료", "Verified"));
    }),
    async close() {
      if (["saved", "verified"].includes(state)) {
        state = "busy";
        await release(true);
      }
    },
  };
}
