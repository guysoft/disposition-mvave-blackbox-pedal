// SPDX-License-Identifier: GPL-3.0-only
import { identify, inspectPackage, latest, maxPackageBytes, readiness } from "./check.js";

const connect = document.querySelector("#connect");
const device = document.querySelector("#device");
const firmware = document.querySelector("#firmware");
const result = document.querySelector("#package");
let access;
if (!navigator.requestMIDIAccess) {
  connect.disabled = true;
  device.textContent = "Web MIDI is unavailable. Open this page over HTTPS or localhost in desktop Chrome or Edge.";
}
connect.addEventListener("click", async () => {
  connect.disabled = true;
  device.textContent = "Checking…";
  try {
    access ??= await navigator.requestMIDIAccess({sysex: true});
    const current = await identify(access);
    const {mode, source, fault, flashSupported} = current;
    device.textContent = `Disposition (${mode})\nInstalled source SHA-256: ${source}\n` +
      `Audio fault: ${fault}; flash ID reported supported: ${flashSupported ? "yes" : "no"}.\n` +
      `Check against ${latest.version}: ${readiness(current)}`;
  } catch (error) {
    device.textContent = `Could not check pedal: ${error.message}`;
  } finally {
    connect.disabled = false;
  }
});

firmware.addEventListener("change", async () => {
  const [file] = firmware.files;
  result.textContent = file ? "Checking locally…" : "No file selected.";
  if (!file) return;
  try {
    if (file.size > maxPackageBytes) throw new Error("File is too large.");
    const pkg = await inspectPackage(new Uint8Array(await file.arrayBuffer()));
    if (firmware.files[0] !== file) return;
    result.textContent = `${pkg.product}\nSHA-256: ${pkg.sha256}\n` +
      (pkg.recognized ? "Matches a known offline-validated BlackBox V17 build. Not cleared for browser flashing." :
        "Unrecognized package. The identifier alone does not establish compatibility.");
  } catch (error) {
    if (firmware.files[0] === file) result.textContent = `File refused: ${error.message}`;
  }
});
