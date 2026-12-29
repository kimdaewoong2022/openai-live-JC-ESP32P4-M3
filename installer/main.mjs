// SPDX-License-Identifier: Apache-2.0
import {ESPLoader, Transport} from "@espressif/esptool-js";
import {createInstaller} from "./flash.mjs";

async function open() {
  const filter = {usbVendorId: 0x303a, usbProductId: 0x1001};
  const port = await navigator.serial.requestPort({filters: [filter]});
  const info = port.getInfo();
  if (info.usbVendorId !== filter.usbVendorId || info.usbProductId !== filter.usbProductId)
    throw new Error("USB2");
  return new ESPLoader({
    transport: new Transport(port), baudrate: 115200,
    // Keep probe messages (including the chip identifier) out of the console.
    terminal: {clean() {}, write() {}, writeLine() {}},
  });
}

const bytes = Uint8Array.from(atob(document.getElementById("firmware").textContent), c => c.charCodeAt(0));
window.live = createInstaller(open, bytes, FIRMWARE_SHA256);
