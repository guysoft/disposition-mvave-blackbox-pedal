// SPDX-License-Identifier: GPL-3.0-only
const tau = 2 * Math.PI;
const notes = [110, 164.81, 220, 196, 146.83, 164.81, 130.81, 196];
const strumNotes = [146.83, 220, 329.63, 369.99, 440];

function signal(source, frame, rate) {
  const t = frame / rate;
  if (source === "pluck") {
    const note = Math.floor(t * 4);
    const age = t - note / 4;
    const a = tau * notes[note % notes.length] * age;
    return 0.34 * (Math.sin(a) + 0.28 * Math.sin(2 * a) + 0.12 * Math.sin(3 * a)) *
      Math.min(1, age * 950) * Math.exp(-age * 17);
  }
  if (source === "chord") {
    const fade = 0.65 - 0.35 * Math.cos(tau * t / 4);
    return 0.105 * fade * (Math.sin(tau * 130.81 * t) + Math.sin(tau * 196 * t) +
      Math.sin(tau * 261.63 * t));
  }
  if (source === "strum") {
    // Same voicing and note spacing as the offline reverb chord demo.
    const age = t % 6;
    if (age >= 2.5) return 0;
    let chord = 0;
    for (let i = 0; i < strumNotes.length; i++) {
      const noteAge = age - i * 0.034;
      if (noteAge < 0) break;
      const a = tau * strumNotes[i] * noteAge;
      chord += (Math.sin(a) + 0.28 * Math.sin(2 * a) + 0.14 * Math.sin(3 * a)) *
        (1 - Math.exp(-noteAge * 220)) * Math.exp(-noteAge * 5);
    }
    return 0.137 * chord;
  }
  if (source === "pad") {
    const age = t % 7;
    if (age >= 3) return 0;
    const swell = Math.sin(Math.PI * age / 3) ** 2;
    return 0.095 * swell * (Math.sin(tau * 110 * age) + Math.sin(tau * 164.81 * age) +
      Math.sin(tau * 261.63 * age) + 0.5 * Math.sin(tau * 329.63 * age));
  }
  if (source === "pulse") {
    const age = t % 0.75;
    return 0.4 * Math.sin(tau * 330 * age) * Math.exp(-age * 130);
  }
  if (source === "strike") {
    const age = t % 3;
    if (age >= 0.2) return 0;
    return 0.42 * Math.exp(-age * 55) * (Math.sin(tau * 210 * age) +
      0.55 * Math.sin(tau * 733 * age) + 0.35 * Math.sin(tau * 1943 * age));
  }
  // Silence feeds zero into the pedal, rather than muting its output.
  return 0;
}

class Disposition extends AudioWorkletProcessor {
  constructor({ processorOptions: { module, savedLoop } }) {
    super();
    this.core = new WebAssembly.Instance(module).exports;
    this.core.emu_init();
    if (savedLoop?.length <= this.core.emu_loop_capacity() && savedLoop?.length >= 16) {
      new Uint8Array(this.core.memory.buffer, this.core.emu_loop(), savedLoop.length).set(savedLoop);
      this.core.emu_loop_restore(savedLoop.length);
    }
    this.held = Boolean(this.core.emu_hold());
    this.virtualDub = false;
    this.dubStatus = 0;
    this.rate = this.core.emu_rate();
    this.state = new Uint8Array(this.core.memory.buffer, this.core.emu_state(),
      this.core.emu_state_size());
    this.phase = this.frame = this.steps = this.lastInput = this.last = this.next = 0;
    this.lastRight = this.nextRight = 0;
    this.source = "pluck";
    this.sourceStart = 0;
    this.snapshotAt = 0;
    this.buttons = Array.from({length: 10}, () => ({down: false, active: false, until: 0, gap: 0}));
    this.port.onmessage = ({data}) => {
      if (data.saveLoop) {
        const length = this.core.emu_loop_save();
        if (length) {
          const loop = new Uint8Array(this.core.memory.buffer, this.core.emu_loop(), length).slice();
          this.port.postMessage({loop}, [loop.buffer]);
        }
      }
      if (data.source !== undefined) {
        this.source = data.source;
        this.sourceStart = this.frame;
      }
      if (data.steps) this.steps += data.steps;
      if ("overdub" in data) this.virtualDub = Boolean(data.overdub) && this.core.emu_dub_status() !== 0;
      if (data.key !== undefined) {
        const button = this.buttons[data.key];
        if (data.down && !button.down) {
          button.down = true;
          button.until = Math.max(this.frame, button.gap) + Math.ceil(this.rate * 0.022);
        } else if (!data.down) {
          button.down = false;
        }
      }
    };
  }

  tick() {
    let keys = 0;
    const debounce = Math.ceil(this.rate * 0.013);
    for (let k = 0; k < this.buttons.length; k++) {
      const b = this.buttons[k];
      if (this.frame >= b.gap && (b.down || this.frame < b.until)) {
        keys |= 1 << k;
        b.active = true;
      } else if (b.active) {
        b.active = false;
        b.gap = this.frame + debounce;
      }
    }
    return keys | (this.virtualDub ? 1 << 10 : 0);
  }

  process(inputs, outputs) {
    const input = inputs[0][0];
    const [out, right] = outputs[0];
    if (!out) return true;
    for (let i = 0; i < out.length; i++) {
      const current = input?.[i] ?? 0;
      this.phase += this.rate;
      while (this.phase >= sampleRate) {
        this.phase -= sampleRate;
        const fraction = 1 - this.phase / this.rate;
        const x = this.source === "live" ? this.lastInput + (current - this.lastInput) * fraction :
          signal(this.source, this.frame - this.sourceStart, this.rate);
        const tick = this.core.emu_tick_due();
        if (tick) this.keys = this.tick();
        this.last = this.next;
        this.lastRight = this.nextRight;
        this.next = this.core.emu_sample(
          Math.round(Math.max(-1, Math.min(0.99999988, x)) * 8388608), this.keys || 0,
          tick ? Math.max(-128, Math.min(128, this.steps)) : 0) / 8388608;
        this.nextRight = this.core.emu_sample_right() / 8388608;
        if (tick) this.steps = 0;
        this.frame++;
      }
      this.lastInput = current;
      // One engine sample of delay permits interpolation without look-ahead.
      out[i] = this.last + (this.next - this.last) * this.phase / sampleRate;
      if (right) right[i] = this.lastRight + (this.nextRight - this.lastRight) * this.phase / sampleRate;
    }
    if (this.frame >= this.snapshotAt) {
      this.snapshotAt = this.frame + Math.round(this.rate * 0.12);
      this.core.emu_snapshot();
      const state = this.state.slice();
      this.port.postMessage({state}, [state.buffer]);
    }
    const held = Boolean(this.core.emu_hold());
    if (held !== this.held) {
      this.held = held;
      this.port.postMessage({held});
    }
    const dub = this.core.emu_dub_status();
    if (dub !== this.dubStatus) {
      if (!dub) this.virtualDub = false;
      if (dub !== 2 && this.dubStatus === 2 && held) this.port.postMessage({held: true});
      this.dubStatus = dub;
      this.port.postMessage({dub});
    }
    return true;
  }
}

registerProcessor("disposition", Disposition);
