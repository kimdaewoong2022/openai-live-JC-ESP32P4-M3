// SPDX-License-Identifier: Apache-2.0
import {build} from "esbuild";
import {createHash} from "node:crypto";
import {readFileSync, writeFileSync, mkdirSync} from "node:fs";
import {fileURLToPath} from "node:url";

process.chdir(fileURLToPath(new URL(".", import.meta.url)));
const read = file => readFileSync(file, "utf8");
const app = readFileSync("../firmware/build/jc_p4_live.bin");
const digest = createHash("sha256").update(app).digest("hex");
const {outputFiles, metafile} = await build({
  entryPoints: ["main.mjs"], write: false, platform: "browser", target: "es2022",
  format: "iife", bundle: true, minify: true, metafile: true,
  define: {FIRMWARE_SHA256: JSON.stringify(digest)},
});
const script = outputFiles[0].text;
const template = read("index.html");
if (outputFiles.length !== 1 || Object.values(metafile.outputs).some(x => x.imports.length) ||
    /<\/script/i.test(script) || template.split("<!--BUNDLE-->").length !== 2)
  throw new Error("Expected a single offline bundle.");
const embedded = '<script id="firmware" type="application/octet-stream">' + app.toString("base64") +
  '</script>\n<script>' + script + '</script>';
mkdirSync("dist", {recursive: true});
writeFileSync("dist/install.html", template.replace("<!--BUNDLE-->", () => embedded));

const licenses = {
  "@espressif/esptool-js": "LICENSE",
  "esp-flasher-stub": "LICENSE-MIT",
  "atob-lite": "LICENSE.md",
  "js-md5": "LICENSE.txt",
  "pako": "LICENSE",
};
const notices = ["Offline installer for JC-ESP32P4-M3", "Copyright 2026 kimdaewoong2022, Apache-2.0"];
const included = new Set(Object.keys(metafile.inputs).filter(x => x.startsWith("node_modules/"))
  .map(x => x.split("/").slice(1, x.startsWith("node_modules/@") ? 3 : 2).join("/")));
for (const pkg of Array.from(included).sort()) {
  if (!licenses[pkg]) throw new Error("Missing license for " + pkg);
  const path = "node_modules/" + pkg + "/";
  const {version} = JSON.parse(read(path + "package.json"));
  notices.push(pkg + " " + version, read(path + licenses[pkg]).trim());
}
writeFileSync("dist/installer-notices.txt", notices.join("\n\n") + "\n");
console.log("Bundled firmware SHA-256", digest);
