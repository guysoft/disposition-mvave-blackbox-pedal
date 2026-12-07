// SPDX-License-Identifier: GPL-3.0-only
const STATUS = 0x60;
const SOURCE = 0x62;
const LEVELS = 0x64;
export const maxPackageBytes = 2 * 1024 * 1024;
const packageHash = "d3bb7a95c53b08f8a93e5c8cbafd6991acca3bdefbdb41c4d40d3efd74d02658";
export const latest = {
  version: "v0.6.0",
  sha256: "940aec9a45db5ed3a7b68b0d0b1de63740c4938dc3dde60f242ae81fdfeea889",
  source: "dfad04e42b52775d7225b501ef32e016e6cc5065247155bbd6372ab8d42a5c6f",
};

const hex = bytes => Array.from(bytes, byte => byte.toString(16).padStart(2, "0")).join("");

export async function inspectPackage(bytes) {
  if (bytes.length < 1044 || bytes.length > maxPackageBytes)
    throw new Error("File size is outside the supported .fwsc range.");
  let product = "";
  for (let i = 0; i < 20; i++) {
    const tag = bytes[i * 48 + 47];
    if (tag !== 0x7d) product += String.fromCharCode((tag - i - 1) & 255);
  }
  if (!/^BlackBox_[0-9]{3}$/.test(product))
    throw new Error("This file has no supported BlackBox package identifier.");
  const sha256 = hex(new Uint8Array(await crypto.subtle.digest("SHA-256", bytes)));
  return {product, sha256, recognized: product === "BlackBox_960" &&
    (sha256 === packageHash || sha256 === latest.sha256)};
}

function pack(bytes) {
  let acc = 0, bits = 0;
  const wire = [0xf0];
  for (const byte of bytes) {
    acc |= byte << bits;
    bits += 8;
    while (bits >= 7) {
      wire.push(acc & 127);
      acc >>= 7;
      bits -= 7;
    }
  }
  if (bits) wire.push(acc);
  wire.push(0xf7);
  return wire;
}

function reply(wire, command) {
  // 39 unpacked bytes occupy 45 MIDI data bytes.
  if (wire.length !== 47 || wire[0] !== 0xf0 || wire[46] !== 0xf7) return;
  let acc = 0, bits = 0;
  const bytes = [];
  for (const byte of wire.slice(1, -1)) {
    if (byte > 127) return;
    acc |= byte << bits;
    bits += 7;
    if (bits >= 8) {
      bytes.push(acc & 255);
      acc >>= 8;
      bits -= 8;
    }
  }
  if (acc || bytes[0] !== 0 || bytes[1] !== 0x59 || bytes[2] !== command ||
      bytes[3] !== 32 || bytes[4] || bytes[5]) return;
  const body = Uint8Array.from(bytes.slice(6, 38));
  if (bytes[38] === (~body.reduce((a, b) => a + b, 0) & 255)) return body;
}

async function query(access, input, output, command, timeout) {
  if (command !== STATUS && command !== SOURCE && command !== LEVELS)
    throw new Error("Not a read-only request.");
  return new Promise((resolve, reject) => {
    function done(error, body) {
      clearTimeout(timer);
      input.removeEventListener("midimessage", receive);
      access.removeEventListener("statechange", checkConnection);
      if (error) reject(error);
      else resolve(body);
    }
    function receive(event) {
      const body = reply(event.data, command);
      if (body) done(null, body);
    }
    function checkConnection() {
      if (input.state !== "connected" || output.state !== "connected")
        done(new Error("Pedal disconnected during the check."));
    }
    const timer = setTimeout(() => done(new Error("No valid reply from Disposition.")), timeout);
    input.addEventListener("midimessage", receive);
    access.addEventListener("statechange", checkConnection);
    try {
      if (input.state !== "connected" || output.state !== "connected") checkConnection();
      else output.send(pack([0, 0x59, command, 0, 0, 0, 255]));
    } catch (error) {
      done(error);
    }
  });
}

export async function identify(access, timeout = 1500) {
  const matching = ports => Array.from(ports.values()).filter(
    port => port.state === "connected" &&
      /^(?:Disposition|Disposition MIDI 1|Disposition:Disposition MIDI 1)$/.test(port.name));
  const inputs = matching(access.inputs), outputs = matching(access.outputs);
  if (inputs.length !== 1 || outputs.length !== 1)
    throw new Error("Connect exactly one pedal already running Disposition over USB MIDI.");
  const [input] = inputs, [output] = outputs;
  try {
    await input.open();
    await output.open();
    const status = await query(access, input, output, STATUS, timeout);
    const data = new DataView(status.buffer);
    const version = data.getUint32(0, true);
    if (version !== 1 && version !== 0x10001)
      throw new Error("Unsupported Disposition diagnostic version.");
    const source = await query(access, input, output, SOURCE, timeout);
    if (!source.some(Boolean)) throw new Error("Missing firmware fingerprint.");
    const levels = new DataView((await query(access, input, output, LEVELS, timeout)).buffer);
    return {mode: version === 1 ? "passthrough" : "granular", source: hex(source),
      fault: data.getUint32(4, true), lateBlocks: data.getUint32(12, true),
      lcdTimeouts: data.getUint32(20, true), flashSupported: data.getUint32(28, true) === 1,
      master: levels.getUint32(24, true)};
  } finally {
    await Promise.allSettled([input.close(), output.close()]);
  }
}

export function readiness(device) {
  if (device.source === latest.source && device.mode === "granular")
    return "This pedal is already running the checked release.";
  if (!device.flashSupported) return "Stopped: the pedal did not report a supported flash ID.";
  if (device.fault || device.lateBlocks || device.lcdTimeouts)
    return "Stopped: the pedal reported a runtime fault, late audio, or LCD timeouts.";
  if (device.master > 32) return "Turn MASTER fully down and run the check again.";
  return "Read-only checks passed. The surveyed board, backup and browser write path still need separate verification.";
}
