// SPDX-License-Identifier: GPL-3.0-only
import assert from "node:assert/strict";
import test from "node:test";
import { identify, inspectPackage, latest, maxPackageBytes, readiness } from "../installer/check.js";

const requests = [
  [240, 0, 50, 1, 3, 0, 0, 64, 127, 247], // runtime_protocol.py STATUS
  [240, 0, 50, 9, 3, 0, 0, 64, 127, 247], // runtime_protocol.py SOURCE
  [240, 0, 50, 17, 3, 0, 0, 64, 127, 247], // runtime_protocol.py LEVELS
];

function fixtureReply(command, body, corrupt = false) {
  const raw = [0, 0x59, command, 32, 0, 0, ...body, ~body.reduce((a, b) => a + b, 0) & 255];
  if (corrupt) raw[38] ^= 1;
  const wire = [0xf0];
  for (let bit = 0; bit < raw.length * 8; bit += 7) {
    const i = bit >> 3, shift = bit & 7;
    wire.push(((raw[i] | ((raw[i + 1] ?? 0) << 8)) >> shift) & 127);
  }
  return Uint8Array.from([...wire, 0xf7]);
}

function mockMidi({corrupt = false, drop = false} = {}) {
  class Port extends EventTarget {
    name = "Disposition";
    state = "connected";
    opened = false;
    async open() { this.opened = true; }
    async close() { this.opened = false; }
  }
  const input = new Port(), output = new Port(), access = new EventTarget(), sent = [];
  access.inputs = new Map([["in", input]]);
  access.outputs = new Map([["out", output]]);
  output.send = wire => {
    const i = sent.length;
    sent.push(wire);
    assert.deepEqual(wire, requests[i]);
    if (drop) {
      input.state = "disconnected";
      access.dispatchEvent(new Event("statechange"));
      return;
    }
    const body = new Uint8Array(32).fill(i === 1 ? 0xab : 0);
    if (!i) body[0] = body[2] = body[28] = 1;
    if (i === 2) body[24] = 100;
    const packet = new Event("midimessage");
    packet.data = fixtureReply(0x60 + 2 * i, body, corrupt);
    input.dispatchEvent(packet);
  };
  return {access, input, output, sent};
}

test("checker sends only read-only diagnostic requests and closes both ports", async () => {
  const {access, input, output, sent} = mockMidi();
  const device = await identify(access);
  assert.deepEqual(device, {
    mode: "granular", source: "ab".repeat(32), fault: 0, lateBlocks: 0,
    lcdTimeouts: 0, flashSupported: true, master: 100,
  });
  assert.match(readiness(device), /Turn MASTER fully down/);
  assert.match(readiness({...device, master: 0}), /Read-only checks passed/);
  assert.match(readiness({...device, fault: 1}), /runtime fault/);
  assert.match(readiness({...device, flashSupported: false}), /supported flash ID/);
  assert.match(readiness({...device, source: latest.source}), /already running/);
  assert.deepEqual(sent, requests);
  assert.ok(!input.opened && !output.opened);
});

test("checker refuses an ambiguous pair without sending, and stops on bad replies or disconnect", async () => {
  const ambiguous = mockMidi();
  ambiguous.access.outputs.set("another", ambiguous.output);
  await assert.rejects(identify(ambiguous.access), /exactly one/);
  assert.deepEqual(ambiguous.sent, []);
  for (const [options, error] of [[{corrupt: true}, /No valid reply/], [{drop: true}, /disconnected/]]) {
    const {access, input, output, sent} = mockMidi(options);
    await assert.rejects(identify(access, 10), error);
    assert.deepEqual(sent, requests.slice(0, 1));
    assert.ok(!input.opened && !output.opened);
  }
});

test("size and marker checks do not mistake a forged product identifier for a known build", async () => {
  await assert.rejects(inspectPackage(new Uint8Array(100)), /size/);
  await assert.rejects(inspectPackage(new Uint8Array(maxPackageBytes + 1)), /size/);
  const bytes = new Uint8Array(1044);
  await assert.rejects(inspectPackage(bytes), /identifier/);
  for (let i = 0; i < 20; i++) {
    const name = "BlackBox_960";
    bytes[i * 48 + 47] = i < name.length ? name.charCodeAt(i) + i + 1 : 0x7d;
  }
  const info = await inspectPackage(bytes);
  assert.match(info.sha256, /^[a-f0-9]{64}$/);
  assert.equal(info.product, "BlackBox_960");
  assert.equal(info.recognized, false);
});
