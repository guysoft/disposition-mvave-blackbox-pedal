// SPDX-License-Identifier: GPL-3.0-only
import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import { readFileSync } from "node:fs";
import test from "node:test";
import { runInNewContext } from "node:vm";

const module = new WebAssembly.Module(readFileSync("build/emulator/pedal.wasm"));

function makeWorklet(rate, onSnapshot = () => {}) {
  let Worklet;
  runInNewContext(readFileSync("emulator/worklet.js", "utf8"), {
    WebAssembly, sampleRate: rate,
    AudioWorkletProcessor: class { port = {postMessage: onSnapshot}; },
    registerProcessor: (_name, klass) => { Worklet = klass; }
  });
  return new Worklet({processorOptions: {module}});
}

test("virtual FX and CAB LEDs read the firmware snapshot, not shortcut presses", () => {
  const core = new WebAssembly.Instance(module).exports;
  core.emu_init();
  const step = (keys, frames = 1200) => {
    for (let i = 0; i < frames; i++) core.emu_sample(0, keys, 0);
    core.emu_snapshot();
    return core.emu_leds();
  };
  assert.equal(step(0), 1);
  assert.equal(step(1 << 1), 1); // FX selects a parameter, not Wet state.
  assert.equal(step(1 << 7), 1); // Wet commits on release too.
  assert.equal(step(1 << 8), 0); // Capture commits on release.
  assert.equal(step(0), 2);
  assert.equal(step(1 << 6), 2); // CAB focus does not change the loop LED.
});

test("browser Wet hold sustains Reverb without capturing the micro-loop", () => {
  const rate = 48000;
  const worklet = makeWorklet(rate);
  const input = new Float32Array(128), output = new Float32Array(128);
  const send = data => worklet.port.onmessage({data});
  const render = seconds => {
    const blocks = Math.ceil(seconds * rate / output.length);
    let power = 0;
    for (let i = 0; i < blocks; i++) {
      worklet.process([[input]], [[output]]);
      for (const x of output) power += x * x;
    }
    return Math.sqrt(power / (blocks * output.length));
  };
  send({source: "live"});
  for (let i = 0; i < input.length; i++) input[i] = 0.2 * Math.sin(i * Math.PI / 32);
  render(1);
  send({key: 7, down: true});
  render(0.55);
  input.fill(0);
  const first = render(1), later = render(4);
  assert.ok(first > 0.005 && later > first * 0.7 && later < first * 1.3);
  assert.equal(worklet.core.emu_hold(), 0, "Wet freeze must not stop the listening micro-looper");
  send({key: 7, down: false});
  render(5);
  assert.ok(render(0.5) < first * 0.05, "release must restore normal decay");
  worklet.core.emu_snapshot();
  assert.equal(worklet.core.emu_leds(), 1, "the long press must not toggle Wet bypass");
});

test("browser sends the same nonzero signal to both outputs by default", () => {
  const worklet = makeWorklet(48000);
  const left = new Float32Array(128), right = new Float32Array(128);
  for (let block = 0; block < 20; block++) {
    worklet.process([[]], [[left, right]]);
    assert.deepEqual(left, right);
  }
  assert.ok(left.some((value) => value !== 0));
});

test("browser DIP settings pan a held Stretch loop across both outputs", () => {
  const rate = 48000;
  const worklet = makeWorklet(rate);
  const input = new Float32Array(128).fill(0.12);
  const left = new Float32Array(128), right = new Float32Array(128);
  const send = (data) => worklet.port.onmessage({data});
  let minSide = 0, maxSide = 0;
  const run = (seconds) => {
    for (let i = 0; i < seconds * rate / 128; i++) {
      worklet.process([[input]], [[left, right]]);
      for (let j = 0; j < left.length; j++) {
        minSide = Math.min(minSide, left[j] - right[j]);
        maxSide = Math.max(maxSide, left[j] - right[j]);
      }
    }
  };
  const button = (key) => {
    send({key, down: true});
    run(0.04);
    send({key, down: false});
    run(0.04);
  };
  const turn = (steps) => { send({steps}); run(0.04); };
  send({source: "live"});
  button(7); // Wet off.
  button(5);
  turn(2); // Faster CLOCK for a short test.
  run(0.3);
  button(8);
  input.fill(0);
  button(0);
  turn(2);
  button(9);
  turn(-1);
  button(9); // Held Tape to Stretch.
  button(0);
  turn(1);
  button(9); // MISO.
  run(0.2);
  assert.equal(minSide, 0);
  assert.equal(maxSide, 0);
  turn(1);
  button(9); // SPREAD.
  run(3.5); // Through both sides even at noon MODIFY.
  assert.ok(minSide < -0.03 && maxSide > 0.03);
  button(9);
  run(0.04); // Allow the short width ramp to finish.
  assert.deepEqual(left, right);
});

test("browser Stretch overdub latches across a clock change and stops on the next hold", () => {
  const rate = 48000;
  const worklet = makeWorklet(rate);
  const input = new Float32Array(128);
  const output = new Float32Array(128);
  const send = (data) => worklet.port.onmessage({data});
  const run = (seconds) => {
    for (let i = 0; i < seconds * rate / 128; i++)
      worklet.process([[input]], [[output]]);
  };
  const button = (key, seconds = 0.04) => {
    send({key, down: true});
    run(seconds);
    send({key, down: false});
    run(0.04);
  };
  button(7); // Wet off for the seed capture.
  run(0.4);
  button(8);
  button(0); // Switches.
  send({steps: 2});
  run(0.04);
  button(9);
  send({steps: -1}); // Tape to Stretch, keeping the held loop.
  run(0.04);
  button(9);
  assert.equal(worklet.core.emu_dub_status(), 1);
  button(0); // DIPs.
  button(9); // LATCH on.
  button(8, 0.55);
  assert.equal(worklet.core.emu_dub_status(), 2);
  button(0); // Advanced.
  button(0); // Performance.
  button(6);
  send({steps: 1}); // Move forward instead of holding at noon.
  run(0.04);
  button(5);
  send({steps: -2});
  run(0.4);
  assert.equal(worklet.core.emu_dub_status(), 2);
  button(8, 0.55);
  assert.equal(worklet.core.emu_dub_status(), 1);
  assert.equal(worklet.core.emu_hold(), 1);
});

test("an aborted overdub hold keeps the loop; the latch survives an Env transit", () => {
  const rate = 48000;
  const worklet = makeWorklet(rate);
  const input = new Float32Array(128);
  const output = new Float32Array(128);
  const send = (data) => worklet.port.onmessage({data});
  const run = (seconds) => {
    for (let i = 0; i < seconds * rate / 128; i++)
      worklet.process([[input]], [[output]]);
  };
  const button = (key, seconds = 0.04) => {
    send({key, down: true});
    run(seconds);
    send({key, down: false});
    run(0.04);
  };
  button(7); // Wet off for the seed capture.
  run(0.4);
  button(8); // Capture.
  button(0); // Switches.
  send({steps: 2});
  run(0.04);
  button(9);
  send({steps: -1}); // Tape to Stretch, keeping the held loop.
  run(0.04);
  button(9);
  assert.equal(worklet.core.emu_dub_status(), 1);
  button(0); // DIPs.
  button(9); // LATCH on.
  // A hold released between the tap window and the overdub threshold
  // must not release the loop or start overdub.
  send({key: 8, down: true});
  run(0.3);
  send({key: 8, down: false});
  run(0.05);
  assert.equal(worklet.core.emu_dub_status(), 1);
  assert.equal(worklet.core.emu_hold(), 1);
  // The full hold latches overdub on.
  button(8, 0.55);
  assert.equal(worklet.core.emu_dub_status(), 2);
  // Switching through Env pauses overdub without dropping the latch.
  button(0); // Advanced.
  button(0); // Performance.
  button(0); // Switches; the cursor still sits on the Loop row.
  button(9); // Reopen the loop picker.
  send({steps: -1}); // Stretch to Env.
  run(0.04);
  button(9); // Apply.
  assert.equal(worklet.core.emu_dub_status(), 0);
  button(9); // Reopen the picker.
  send({steps: 1}); // Env back to Stretch.
  run(0.04);
  button(9); // Apply.
  assert.equal(worklet.core.emu_dub_status(), 2);
  assert.equal(worklet.core.emu_hold(), 1);
});

test("a layered loop keeps playing through the alert and releases only on Yes", () => {
  const rate = 48000;
  const worklet = makeWorklet(rate);
  const output = new Float32Array(128);
  const core = worklet.core;
  const send = (data) => worklet.port.onmessage({data});
  const run = (seconds) => {
    let peak = 0;
    for (let i = 0; i < seconds * rate / 128; i++) {
      worklet.process([[]], [[output]]);
      for (const value of output) peak = Math.max(peak, Math.abs(value));
    }
    return peak;
  };
  const button = (key, seconds = 0.04) => {
    send({key, down: true});
    run(seconds);
    send({key, down: false});
    run(0.04);
  };
  button(7); // Dry seed and playback.
  run(0.5);
  button(8);
  send({source: "chord"});
  button(8, 0.8); // Momentary overdub.
  send({source: "silence"});
  button(8);
  assert.equal(core.emu_confirm(), 1);
  assert.ok(run(0.15) > 0.01); // Only the held loop can make sound.
  assert.equal(core.emu_hold(), 1);
  const length = core.emu_loop_save();
  const restored = new WebAssembly.Instance(module).exports;
  restored.emu_init();
  new Uint8Array(restored.memory.buffer, restored.emu_loop(), length)
    .set(new Uint8Array(core.memory.buffer, core.emu_loop(), length));
  assert.equal(restored.emu_loop_restore(length), 1);
  for (let i = 0; i < 1000; i++) restored.emu_sample(0, 1 << 8, 0);
  for (let i = 0; i < 1000; i++) restored.emu_sample(0, 0, 0);
  assert.equal(restored.emu_confirm(), 1);
  button(8); // No.
  assert.equal(core.emu_confirm(), 0);
  assert.equal(core.emu_hold(), 1);
  button(8);
  run(3.05);
  assert.equal(core.emu_confirm(), 0);
  assert.equal(core.emu_hold(), 1);
  button(8);
  button(7); // Yes.
  assert.equal(core.emu_confirm(), 0);
  assert.equal(core.emu_hold(), 0);
  assert.equal(run(0.1), 0);
});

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
    let snapshots = 0;
    const worklet = makeWorklet(rate, () => snapshots++);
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
    for (const source of ["pluck", "chord", "strum", "pad", "pulse", "strike"]) {
      worklet.port.onmessage({data: {source}});
      assert.ok(process(0.8) > 0.02, `${source} should be audible`);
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
    worklet.port.onmessage({data: {source: "silence"}});
    process(3);
    assert.ok(process(0.4) < 0.01, "Silence should ignore connected audio input");
    assert.ok(snapshots > 10);
  });
}

test("max Reverb on the browser pluck keeps a smooth tail and decays to silence", () => {
  const rate = 48000;
  const worklet = makeWorklet(rate);
  const input = new Float32Array(128);
  const output = new Float32Array(128);
  const send = (data) => worklet.port.onmessage({data});
  function render(seconds) {
    let sum = 0, edgeSum = 0, peak = 0, previous = 0, slope = 0;
    const blocks = Math.ceil(seconds * rate / output.length);
    for (let block = 0; block < blocks; block++) {
      worklet.process([[input]], [[output]]);
      for (let i = 0; i < output.length; i++) {
        const x = output[i];
        sum += x * x;
        peak = Math.max(peak, Math.abs(x));
        const nextSlope = x - previous;
        // Second difference emphasizes fast changes such as hiss and clicks.
        if (block || i >= 2) edgeSum += (nextSlope - slope) ** 2;
        previous = x;
        slope = nextSlope;
      }
    }
    return { rms: Math.sqrt(sum / (blocks * output.length)), peak, edgeRatio: edgeSum / sum };
  }
  function knob(key, steps) {
    send({key, down: true});
    render(0.064);
    send({key, down: false, steps});
    render(0.064);
  }
  // Configure through the same controls the page uses, with zero input.
  send({source: "live"});
  knob(1, 128); // TIME
  knob(4, 128); // MODIFY
  knob(2, -128);
  send({steps: 16}); // MIX at noon: unity dry and wet.
  assert.equal(render(0.064).peak, 0, "idle wet tank must be silent");
  send({source: "pluck"});
  const phrase = render(4);
  send({source: "silence"}); // stop feeding the tank without clearing it
  const tail = render(1);
  const later = render(3);
  render(8);
  const silent = render(1);
  assert.ok(phrase.peak > 0.1 && phrase.peak < 0.95, `phrase peak: ${phrase.peak}`);
  assert.ok(tail.rms > 0.01, `tail should be audible: ${tail.rms}`);
  assert.ok(tail.edgeRatio < 0.001, `excess fast variation in the tail: ${tail.edgeRatio}`);
  assert.ok(later.rms < tail.rms, "tail must decay once the source stops");
  assert.ok(silent.peak <= 1 / 32768, `late tail exceeds one PCM16 step: ${silent.peak}`);
});
