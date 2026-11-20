// SPDX-License-Identifier: GPL-3.0-only
import { controls, valueText, frameAt, grainAt, sprayRegions } from "./model.mjs";

const canvas = document.querySelector("#screen");
const ctx = canvas.getContext("2d");
const audio = document.querySelector("#audio");
const play = document.querySelector("#play");
const seek = document.querySelector("#seek");
const status = document.querySelector("#status");
const reducedMotion = matchMedia("(prefers-reduced-motion: reduce)");
let scene, selected = "size", lastTime = -1;
const mint = "#9ee9ca", violet = "#ae9ce3", amber = "#e1b97d";

function text(message, x, y, color = "#e5eee6", size = 10) {
  ctx.fillStyle = color;
  ctx.font = `${size}px monospace`;
  ctx.fillText(message, x, y);
}

function line(x1, y1, x2, y2, color) {
  ctx.strokeStyle = color;
  ctx.beginPath(); ctx.moveTo(x1, y1); ctx.lineTo(x2, y2); ctx.stroke();
}

function draw(time) {
  if (!scene) return;
  const frame = frameAt(scene.frames, time);
  const delta = Math.min(0.05, Math.max(0, time - frame.t));
  ctx.fillStyle = "#0b1417"; ctx.fillRect(0, 0, 240, 240);
  text("DISPOSITION", 12, 18, mint, 10);
  text(frame.frozen ? "FROZEN" : "LISTENING", 165, 18, frame.frozen ? violet : amber, 9);
  line(12, 28, 228, 28, "#293b3b");

  const left = 14, width = 212, baseline = 119;
  const radius = frame.valid ? scene.params.spray * scene.sampleRate / 1000 / frame.valid : 0;
  for (const [a, b] of sprayRegions(frame.position, radius)) {
    ctx.fillStyle = selected === "spray" ? "#ae9ce333" : "#ae9ce316";
    ctx.fillRect(left + a * width, 43, (b - a) * width, 102);
  }
  line(left, baseline, left + width, baseline, "#34484a");
  frame.wave.forEach((peak, i) => {
    const x = left + i * width / frame.wave.length;
    line(x, baseline - peak * 32, x, baseline + peak * 32, "#72938d");
  });
  const sourceX = left + frame.position * width;
  line(sourceX, 39, sourceX, 151, violet);
  text("SOURCE", Math.min(190, Math.max(14, sourceX - 16)), 161, violet, 7);
  if (!frame.frozen && frame.valid) {
    const writeX = left + frame.write * width;
    line(writeX, 99, writeX, 143, amber);
  }

  let count = 0;
  for (const raw of frame.grains) {
    const grain = grainAt(raw, delta, scene.sampleRate, frame.valid);
    if (!grain) continue;
    count++;
    const x = left + grain.position * width;
    const y = 52 + (grain.id % 5) * 10;
    const length = Math.max(3, Math.min(24, grain.duration / scene.sampleRate * 120));
    const direction = Math.sign(grain.rate) || 1;
    // Clip trails at the edge rather than drawing false paths across buffer wrap.
    const tail = Math.max(left, Math.min(left + width, x - direction * length));
    ctx.globalAlpha = 0.25 + grain.envelope * 0.75;
    line(tail, y, x, y, mint);
    line(x - direction * 3, y - 2, x, y, mint);
    line(x - direction * 3, y + 2, x, y, mint);
    line(x, 111, x, 127, mint);
    ctx.globalAlpha = 1;
  }
  text(`${count} GRAINS`, 14, 177, mint, 8);
  text(`${(frame.valid / scene.sampleRate).toFixed(1)}s MEMORY`, 150, 177, "#92a9a2", 8);
  line(12, 184, 228, 184, "#293b3b");
  text(`${controls[selected].name} ${valueText(selected, scene.params)}`, 14, 201, mint, 12);
  text(controls[selected].help, 14, 216, "#b2beb8", 8);
  text("OFFLINE RENDER / NOT LIVE CONTROLS", 14, 232, "#748b83", 7);
  document.querySelector("#time").textContent = `${time.toFixed(2)} s`;
  if (document.activeElement !== seek) seek.value = time;
}

function loop() {
  if (scene && (!audio.paused || lastTime !== audio.currentTime)) {
    // Reduced-motion preference keeps real source markers, but lowers update rate.
    if (!reducedMotion.matches || Math.abs(lastTime - audio.currentTime) >= 0.2 || audio.paused) {
      draw(audio.currentTime);
      lastTime = audio.currentTime;
    }
  }
  requestAnimationFrame(loop);
}

play.addEventListener("click", async () => {
  if (!audio.paused) { audio.pause(); return; }
  if (audio.ended) audio.currentTime = 0;
  try { await audio.play(); }
  catch (error) { status.textContent = `Audio could not start: ${error.message}`; }
});
audio.addEventListener("play", () => { play.textContent = "Pause audio + grains"; });
audio.addEventListener("pause", () => { play.textContent = "Play audio + grains"; });
audio.addEventListener("error", () => {
  status.textContent = "Audio unavailable. Run make demo, then reload.";
});
seek.addEventListener("input", () => {
  audio.currentTime = Number(seek.value);
  draw(Number(seek.value));
});

try {
  const [response, wav] = await Promise.all([
    fetch("artifacts/demo.json", { cache: "no-store" }),
    fetch("artifacts/demo.wav", { cache: "no-store" }),
  ]);
  if (!response.ok || !wav.ok) throw new Error(`HTTP ${response.status}/${wav.status}`);
  scene = await response.json();
  if (scene.version !== 1 || !scene.frames?.length) throw new Error("Unsupported telemetry");
  // A blob URL supports seeking even when the simple static server has no
  // HTTP Range support. Do not let the timeline silently snap back to zero.
  const metadata = new Promise((resolve, reject) => {
    audio.addEventListener("loadedmetadata", resolve, { once: true });
    audio.addEventListener("error", () => reject(new Error("Audio metadata unavailable")), { once: true });
  });
  audio.src = URL.createObjectURL(await wav.blob());
  await metadata;
  for (const [key, control] of Object.entries(controls)) {
    const button = document.createElement("button");
    button.className = "control";
    button.setAttribute("aria-pressed", String(key === selected));
    const label = document.createElement("small");
    label.textContent = control.name;
    const value = document.createElement("strong");
    value.textContent = valueText(key, scene.params);
    button.append(label, value);
    button.title = control.help;
    button.addEventListener("click", () => {
      selected = key;
      for (const sibling of button.parentElement.children)
        sibling.setAttribute("aria-pressed", String(sibling === button));
      draw(audio.currentTime);
    });
    document.querySelector("#controls").append(button);
  }
  seek.max = scene.duration; seek.disabled = false;
  play.disabled = false; play.textContent = "Play audio + grains";
  document.querySelector("#scene").textContent = `${scene.scene} / ${scene.duration.toFixed(1)} s`;
  status.textContent = "Actual C-engine telemetry · listen for 2 s, then explore frozen memory.";
  draw(0); loop();
} catch (error) {
  status.textContent = `No render loaded (${error.message}). Run make demo, then reload this page.`;
  play.textContent = "Run make demo first";
}
