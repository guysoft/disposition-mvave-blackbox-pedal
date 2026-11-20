// SPDX-License-Identifier: GPL-3.0-only
// Optional browser check using an existing disposable Chromium debug session.
// Does not start a browser, install packages, or connect to pedal hardware.
import assert from "node:assert/strict";
import { mkdir, writeFile } from "node:fs/promises";

const debugPort = Number(process.env.CHROME_DEBUG_PORT || 9228);
const pages = await (await fetch(`http://127.0.0.1:${debugPort}/json/list`)).json();
const page = pages.find(p => p.type === "page" && p.url.startsWith("http://127.0.0.1:8765/"));
assert.ok(page, "Open the preview in a disposable remote-debug Chromium session first.");
const socket = new WebSocket(page.webSocketDebuggerUrl);
await new Promise((resolve, reject) => {
  socket.addEventListener("open", resolve, { once: true });
  socket.addEventListener("error", reject, { once: true });
});
let nextId = 0;
const pending = new Map(), errors = [];
socket.addEventListener("message", event => {
  const reply = JSON.parse(event.data);
  if (reply.method === "Runtime.exceptionThrown") errors.push(reply.params.exceptionDetails.text);
  if (!reply.id) return;
  const request = pending.get(reply.id);
  if (!request) return;
  pending.delete(reply.id);
  clearTimeout(request.timer);
  if (reply.error) request.reject(new Error(JSON.stringify(reply.error)));
  else request.resolve(reply.result);
});
function command(method, params = {}) {
  return new Promise((resolve, reject) => {
    const id = ++nextId;
    const timer = setTimeout(() => {
      pending.delete(id);
      reject(new Error(`Browser command timed out: ${method}`));
    }, 10000);
    pending.set(id, {resolve, reject, timer});
    socket.send(JSON.stringify({id, method, params}));
  });
}
async function evaluate(expression, userGesture = false) {
  const result = await command("Runtime.evaluate", {
    expression, awaitPromise: true, returnByValue: true, userGesture,
  });
  assert.ok(!result.exceptionDetails, JSON.stringify(result.exceptionDetails));
  return result.result.value;
}

try {
  await command("Runtime.enable");
  await command("Page.enable");
  const loaded = new Promise((resolve, reject) => {
    const timeout = setTimeout(() => {
      socket.removeEventListener("message", onLoad);
      reject(new Error("Page load timed out"));
    }, 5000);
    function onLoad(event) {
      if (JSON.parse(event.data).method === "Page.loadEventFired") {
        clearTimeout(timeout);
        socket.removeEventListener("message", onLoad);
        resolve();
      }
    }
    socket.addEventListener("message", onLoad);
  });
  await command("Page.reload", {ignoreCache: true});
  await loaded;
  await evaluate(`new Promise((resolve, reject) => {
    const button = document.querySelector("#play");
    if (button && !button.disabled) return resolve(true);
    const timeout = setTimeout(() => { observer.disconnect(); reject(new Error("Render did not load")); }, 5000);
    const observer = new MutationObserver(() => {
      if (!button.disabled) { clearTimeout(timeout); observer.disconnect(); resolve(true); }
    });
    observer.observe(button, {attributes:true});
  })`);
  await evaluate(`new Promise((resolve, reject) => {
    const audio = document.querySelector("#audio");
    if (audio.readyState >= 1) return resolve(true);
    audio.addEventListener("loadedmetadata", () => resolve(true), {once:true});
    audio.addEventListener("error", () => reject(new Error("Audio load failed")), {once:true});
  })`);
  assert.equal(await evaluate('document.querySelectorAll(".control").length'), 6);
  await command("Emulation.setDeviceMetricsOverride", {
    width: 1200, height: 1100, deviceScaleFactor: 1, mobile: false,
  });
  await evaluate(`(() => {
    document.querySelectorAll(".control")[2].click();
    const seek = document.querySelector("#seek");
    seek.value = "3.25";
    seek.dispatchEvent(new Event("input"));
  })()`);
  assert.equal(await evaluate('document.querySelector("#time").textContent'), "3.25 s");
  assert.equal(await evaluate('document.querySelectorAll(".control")[2].getAttribute("aria-pressed")'), "true");
  assert.equal(await evaluate('document.querySelector("audio").currentTime'), 3.25);
  const playback = await evaluate(`new Promise((resolve, reject) => {
    const audio = document.querySelector("audio");
    audio.muted = true; // Check decoding/clock progress without playing into speakers.
    const timeout = setTimeout(() => {
      audio.pause();
      reject(new Error("Muted playback clock did not advance"));
    }, 3000);
    function progress() {
      if (audio.currentTime <= 3.25) return;
      clearTimeout(timeout);
      audio.removeEventListener("timeupdate", progress);
      audio.pause();
      resolve(audio.currentTime);
    }
    audio.addEventListener("timeupdate", progress);
    audio.play().catch(error => {
      clearTimeout(timeout);
      audio.removeEventListener("timeupdate", progress);
      reject(error);
    });
  })`, true);
  assert.ok(playback > 3.25);
  await evaluate(`(() => {
    const seek = document.querySelector("#seek");
    seek.value = "3.25"; seek.dispatchEvent(new Event("input"));
  })()`);
  // Allow the compositor to consume the actual canvas changes.
  await evaluate("new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)))");
  await mkdir("artifacts", {recursive: true});
  const desktop = await command("Page.captureScreenshot", {format: "png"});
  await writeFile("artifacts/preview-frozen.png", Buffer.from(desktop.data, "base64"));
  const canvas = await evaluate('document.querySelector("#screen").toDataURL("image/png").split(",")[1]');
  await writeFile("artifacts/screen-240.png", Buffer.from(canvas, "base64"));
  await command("Emulation.setDeviceMetricsOverride", {
    width: 390, height: 844, deviceScaleFactor: 1, mobile: true,
  });
  assert.ok(await evaluate("document.documentElement.scrollWidth <= window.innerWidth"),
    "Mobile layout must not overflow horizontally.");
  await evaluate("new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)))");
  const mobile = await command("Page.captureScreenshot", {format: "png", captureBeyondViewport: true});
  await writeFile("artifacts/preview-mobile.png", Buffer.from(mobile.data, "base64"));
  assert.deepEqual(errors, []);
  console.log("Browser smoke passed: load, selection, seek, muted playback clock, desktop/mobile screenshots.");
} finally {
  socket.close();
}
