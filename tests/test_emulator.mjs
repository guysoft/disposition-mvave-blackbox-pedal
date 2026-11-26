// SPDX-License-Identifier: GPL-3.0-only
import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import { readFileSync } from "node:fs";
import test from "node:test";
import { runInNewContext } from "node:vm";

const module = new WebAssembly.Module(readFileSync("build/emulator/pedal.wasm"));

test("held PCM restores audibly; released and malformed loops do not", () => {
  const core = new WebAssembly.Instance(module).exports;
  core.emu_init();
  for (let i = 0; i < core.emu_rate(); i++) core.emu_sample(i % 64 < 32 ? 1000000 : -1000000, 0, 0);
  for (let i = 0; i < 1000; i++) core.emu_sample(0, 1 << 8, 0);
  for (let i = 0; i < 1000; i++) core.emu_sample(0, 0, 0);
  assert.equal(core.emu_hold(), 1);
  const length = core.emu_loop_save();
  assert.ok(length > 16);
  const fresh = new WebAssembly.Instance(module).exports;
  fresh.emu_init();
  const dst = new Uint8Array(fresh.memory.buffer, fresh.emu_loop(), length);
  dst.set(new Uint8Array(core.memory.buffer, core.emu_loop(), length));
  assert.equal(fresh.emu_loop_restore(length - 1), 0);
  assert.equal(fresh.emu_hold(), 0);
  assert.equal(fresh.emu_loop_restore(length), 1);
  assert.equal(fresh.emu_hold(), 1);
  let peak = 0;
  for (let i = 0; i < 1000; i++) peak = Math.max(peak, Math.abs(fresh.emu_sample(0, 0, 0)));
  assert.ok(peak > 10000);
  for (let i = 0; i < 1000; i++) fresh.emu_sample(0, 1 << 8, 0);
  for (let i = 0; i < 1000; i++) fresh.emu_sample(0, 0, 0);
  assert.equal(fresh.emu_hold(), 0);
  assert.equal(fresh.emu_loop_save(), 0);
});

test("native and Wasm match for knob edits, capture, release and LCD rendering", () => {
  const core = new WebAssembly.Instance(module).exports;
  core.emu_init();
  const frames = core.emu_rate() * 3;
  const input = Buffer.alloc(frames * 4);
  const output = Buffer.alloc(input.length);
  let rng = 4427;
  for (let f = 0; f < frames; f++) {
    rng = (Math.imul(rng, 1664525) + 1013904223) >>> 0;
    const x = f < 74000 ? (rng >>> 19) - 4096 : 0;
    const keys = f > 220 && f < 1600 ? 4 : f > 50000 && f < 52000 ? 128 :
      f > 100000 && f < 102000 ? 128 : 0;
    const step = core.emu_tick_due() && f > 2000 && f < 2200 ? 1 : 0;
    input.writeUInt16LE(x + 32768, f * 4);
    input[f * 4 + 2] = keys;
    input[f * 4 + 3] = step;
    output.writeInt32LE(core.emu_sample(x * 256, keys, step), f * 4);
  }
  core.emu_snapshot();
  const pixels = Buffer.from(core.memory.buffer, core.emu_draw(), 240 * 240 * 2);
  const native = spawnSync("build/emulator-native", {input, maxBuffer: 2 ** 21});
  assert.equal(native.status, 0, native.stderr.toString());
  assert.deepEqual(native.stdout, Buffer.concat([output, pixels]));
});

for (const rate of [44100, 48000]) {
  test(`worklet resampling and source selection at ${rate} Hz`, () => {
    let Worklet;
    let snapshots = 0;
    runInNewContext(readFileSync("emulator/worklet.js", "utf8"), {
      WebAssembly, sampleRate: rate,
      AudioWorkletProcessor: class { port = {postMessage: () => snapshots++}; },
      registerProcessor: (_name, klass) => { Worklet = klass; }
    });
    const worklet = new Worklet({processorOptions: {module}});
    const input = new Float32Array(128);
    const output = new Float32Array(128);
    const process = (seconds) => {
      let peak = 0;
      for (let i = 0; i < seconds * rate / 128; i++) {
        assert.equal(worklet.process([[input]], [[output]]), true);
        for (const x of output) {
          assert.ok(Number.isFinite(x) && Math.abs(x) <= 1);
          peak = Math.max(peak, Math.abs(x));
        }
      }
      return peak;
    };
    for (const source of ["pluck", "chord", "pulse"]) {
      worklet.port.onmessage({data: {source}});
      assert.ok(process(0.4) > 0.02);
    }
    worklet.port.onmessage({data: {source: "live", key: 0, down: true}});
    worklet.port.onmessage({data: {key: 0, down: false}});
    process(3);
    assert.equal(worklet.core.emu_view(), 2);
    worklet.port.onmessage({data: {key: 0, down: true}});
    worklet.port.onmessage({data: {key: 0, down: false}});
    assert.ok(process(0.4) < 0.01);
    assert.equal(worklet.core.emu_view(), 3);
    for (let i = 0; i < input.length; i++) input[i] = 0.25 * Math.sin(i * Math.PI / 32);
    assert.ok(process(0.4) > 0.02);
    assert.ok(snapshots > 10);
  });
}
