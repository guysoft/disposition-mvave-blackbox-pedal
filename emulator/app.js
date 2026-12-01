// SPDX-License-Identifier: GPL-3.0-only
const $ = id => document.getElementById(id);
const start = $("start"), source = $("source"), device = $("device");
const monitor = $("monitor"), status = $("status"), volume = $("volume");
const stretch = $("stretch");
const canvas = $("lcd"), ctx = canvas.getContext("2d");
const image = ctx.createImageData(240, 240);
const controls = $("controls"), para = $("para-turn");
const fx = controls.querySelector('[data-key="1"]'), cab = controls.querySelector('[data-key="6"]');
let audio, node, gain, stream, inputNode, renderer;
let inputRequest = 0;
let monitoring = false;
const loopKey = "disposition-held-pcm-v1";
function loadLoop() {
  try {
    const text = localStorage.getItem(loopKey);
    if (text && text.length < 90000) return Uint8Array.from(atob(text), c => c.charCodeAt(0));
  } catch { /* Browser storage may be disabled. */ }
}
function storeLoop(loop) {
  try {
    if (!loop) localStorage.removeItem(loopKey);
    else {
      let bytes = "";
      for (const value of loop) bytes += String.fromCharCode(value);
      localStorage.setItem(loopKey, btoa(bytes));
    }
  } catch { /* Keep playing if the browser cannot save. */ }
}

function draw() {
  const pixels = new DataView(renderer.memory.buffer, renderer.emu_draw(), 240 * 240 * 2);
  for (let i = 0; i < 240 * 240; i++) {
    const c = pixels.getUint16(i * 2);
    image.data[i * 4] = (c >> 11) * 255 / 31;
    image.data[i * 4 + 1] = ((c >> 5) & 63) * 255 / 63;
    image.data[i * 4 + 2] = (c & 31) * 255 / 31;
    image.data[i * 4 + 3] = 255;
  }
  ctx.putImageData(image, 0, 0);
  canvas.dataset.view = renderer.emu_view();
  const leds = controls.disabled ? 0 : renderer.emu_leds();
  fx.dataset.lit = String(Boolean(leds & 1));
  cab.dataset.lit = String(Boolean(leds & 2));
}

async function load() {
  const response = await fetch("pedal.wasm");
  if (!response.ok) throw new Error(` pedal.wasm: HTTP ${response.status}`);
  const module = await WebAssembly.compile(await response.arrayBuffer());
  renderer = new WebAssembly.Instance(module).exports;
  renderer.emu_init();
  const saved = loadLoop();
  if (saved?.length >= 16 && saved.length <= renderer.emu_loop_capacity()) {
    new Uint8Array(renderer.memory.buffer, renderer.emu_loop(), saved.length).set(saved);
    renderer.emu_loop_restore(saved.length);
  }
  renderer.emu_snapshot();
  draw();
  return module;
}

const moduleReady = load().catch(error => {
  status.textContent = `Could not load simulator: ${error.message}`;
  start.disabled = true;
  return null;
});

function setGain() {
  volume.parentElement.style.setProperty("--angle", `${Number(volume.value) * 2.7 - 135}deg`);
  if (!gain) return;
  const position = Number(volume.value) / 50;
  const level = source.value === "live" && !monitoring ? 0 :
    position <= 1 ? position : 1 + (position - 1) * 0.5;
  gain.gain.setTargetAtTime(level, audio.currentTime, 0.01);
}

function stopInput() {
  inputNode?.disconnect();
  stream?.getTracks().forEach(track => track.stop());
  stream = inputNode = undefined;
  monitoring = false;
  monitor.setAttribute("aria-pressed", "false");
  monitor.textContent = "Monitor live audio";
}

async function applySource(deviceId = "") {
  const mode = source.value;
  const ticket = ++inputRequest;
  stopInput();
  monitor.hidden = $("device-label").hidden = true;
  setGain();
  node?.port.postMessage({source: mode});
  if (mode !== "live") {
    status.textContent = mode === "silence" ? "No input. Held loops and effect tails can still play." :
      node ? `Playing ${source.selectedOptions[0].textContent.toLowerCase()}.` :
      "Press Start audio to play the selected test signal.";
    return;
  }
  if (!node) {
    status.textContent = "Press Start audio to connect a mic or audio interface.";
    return;
  }
  status.textContent = "Waiting for audio input permission…";
  try {
    const media = navigator.mediaDevices;
    if (!media?.getUserMedia) throw new Error("Live input requires HTTPS and browser support.");
    const settings = {echoCancellation: false, noiseSuppression: false, autoGainControl: false};
    if (deviceId) settings.deviceId = {exact: deviceId};
    const candidate = await media.getUserMedia({audio: settings});
    if (ticket !== inputRequest) {
      candidate.getTracks().forEach(track => track.stop());
      return;
    }
    stream = candidate;
    inputNode = audio.createMediaStreamSource(stream);
    inputNode.connect(node);
    const track = stream.getAudioTracks()[0];
    track.addEventListener("ended", () => {
      if (ticket !== inputRequest) return;
      stopInput();
      setGain();
      monitor.hidden = true;
      status.textContent = "Live input disconnected. Choose a device or another source.";
    });
    const all = await media.enumerateDevices().catch(() => []);
    if (ticket !== inputRequest || track.readyState === "ended") return;
    const options = all.filter(d => d.kind === "audioinput" && d.deviceId);
    device.replaceChildren(...options.map((d, i) => new Option(d.label || `Input ${i + 1}`, d.deviceId)));
    const active = track.getSettings().deviceId;
    if (options.some(d => d.deviceId === active)) device.value = active;
    $("device-label").hidden = !options.length;
    monitor.hidden = false;
    status.textContent = "Live input connected. Monitoring is muted; use headphones before enabling it.";
  } catch (error) {
    if (ticket !== inputRequest) return;
    stopInput();
    setGain();
    status.textContent = `Live input unavailable: ${error.message} Choose a test signal or reselect Live input to retry.`;
  }
}

start.addEventListener("click", async () => {
  start.disabled = true;
  try {
    const Audio = window.AudioContext || window.webkitAudioContext;
    if (!Audio) throw new Error("This browser does not support Web Audio.");
    audio = new Audio({latencyHint: "interactive"});
    await audio.resume();
    const module = await moduleReady;
    if (!module) throw new Error("The simulator failed to load.");
    await audio.audioWorklet.addModule("worklet.js");
    node = new AudioWorkletNode(audio, "disposition", {
      numberOfInputs: 1, numberOfOutputs: 1, outputChannelCount: [1],
      channelCount: 1, channelCountMode: "explicit",
      processorOptions: {module, savedLoop: loadLoop(), softStretch: stretch.value === "soft"}
    });
    gain = audio.createGain();
    gain.gain.value = 0;
    node.connect(gain).connect(audio.destination);
    const state = new Uint8Array(renderer.memory.buffer, renderer.emu_state(), renderer.emu_state_size());
    node.port.onmessage = ({data}) => {
      if (data.state) {
        state.set(data.state);
        stretch.value = data.softStretch ? "soft" : "slice";
        draw();
      }
      else if (data.loop) storeLoop(data.loop);
      else if (data.held) node.port.postMessage({saveLoop: true});
      else if (data.held === false) storeLoop(null);
    };
    node.addEventListener("processorerror", () => {
      stopInput();
      controls.disabled = true;
      draw();
      status.textContent = "The audio engine stopped. Reload to retry.";
    });
    start.textContent = "Audio running";
    controls.disabled = false;
    await applySource();
  } catch (error) {
    await audio?.close().catch(() => {});
    audio = node = gain = undefined;
    start.disabled = false;
    status.textContent = `Could not start audio: ${error.message}`;
  }
});

source.addEventListener("change", () => applySource());
stretch.addEventListener("change", () => node?.port.postMessage({softStretch: stretch.value === "soft"}));
device.addEventListener("change", () => applySource(device.value));
volume.addEventListener("input", setGain);
monitor.addEventListener("click", () => {
  if (!stream) return;
  monitoring = !monitoring;
  monitor.setAttribute("aria-pressed", String(monitoring));
  monitor.textContent = monitoring ? "Mute live monitoring" : "Monitor live audio";
  setGain();
});
window.addEventListener("pagehide", () => { inputRequest++; stopInput(); setGain(); });

for (const button of document.querySelectorAll("[data-key]")) {
  const key = Number(button.dataset.key);
  let held = false;
  function send(down) {
    if (held === down) return;
    held = down;
    node?.port.postMessage({key, down});
  }
  button.addEventListener("pointerdown", event => {
    if (event.button !== 0) return;
    button.setPointerCapture(event.pointerId);
    send(true);
  });
  for (const event of ["pointerup", "pointercancel", "lostpointercapture", "blur"])
    button.addEventListener(event, () => send(false));
  const isPress = event => event.key === " " || event.key === "Enter";
  button.addEventListener("keydown", event => {
    if (isPress(event)) { event.preventDefault(); send(true); }
  });
  button.addEventListener("keyup", event => {
    if (isPress(event)) { event.preventDefault(); send(false); }
  });
  button.addEventListener("click", event => {
    if (event.detail === 0 && !held) { send(true); send(false); }
  });
}

let turnPointer, turnY, turnAngle = 0;
function turnPara(steps) {
  if (!steps || controls.disabled) return;
  turnAngle = (turnAngle + steps * 15) % 360;
  para.style.setProperty("--angle", `${turnAngle}deg`);
  node?.port.postMessage({steps});
}
para.addEventListener("pointerdown", event => {
  if (event.button !== 0 || turnPointer !== undefined) return;
  turnPointer = event.pointerId;
  turnY = event.clientY;
  para.setPointerCapture(turnPointer);
});
para.addEventListener("pointermove", event => {
  if (event.pointerId !== turnPointer) return;
  const steps = Math.trunc((turnY - event.clientY) / 8);
  turnY -= steps * 8;
  turnPara(steps);
});
for (const name of ["pointerup", "pointercancel", "lostpointercapture"])
  para.addEventListener(name, event => {
    if (event.pointerId === turnPointer) turnPointer = undefined;
  });
para.addEventListener("wheel", event => {
  if (controls.disabled || event.ctrlKey || !event.deltaY) return;
  event.preventDefault();
  turnPara(-Math.sign(event.deltaY));
}, {passive: false});
para.addEventListener("keydown", event => {
  if (!["ArrowUp", "ArrowRight", "ArrowDown", "ArrowLeft"].includes(event.key)) return;
  event.preventDefault();
  turnPara(event.key === "ArrowUp" || event.key === "ArrowRight" ? 1 : -1);
});
