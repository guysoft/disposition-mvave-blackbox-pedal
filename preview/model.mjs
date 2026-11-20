// SPDX-License-Identifier: GPL-3.0-only
export const controls = {
  size: { name: "SIZE", help: "How long each fragment plays.", unit: " ms" },
  density: { name: "DENSITY", help: "How often a new grain starts.", unit: " /s" },
  spray: { name: "SPRAY", help: "Scatter starts around the source.", unit: " ms" },
  rate: { name: "RATE", help: "Grain speed changes pitch too.", unit: "×" },
  scan: { name: "SCAN", help: "Move the source through memory.", unit: "×" },
  mix: { name: "MIX", help: "Balance live input and grains.", unit: "%" },
};

export function valueText(key, params) {
  const value = key === "mix" ? Math.round(params[key] * 100) : params[key];
  return `${value}${controls[key].unit}`;
}

export function frameAt(frames, time) {
  let low = 0, high = frames.length - 1;
  while (low < high) {
    const mid = Math.ceil((low + high) / 2);
    if (frames[mid].t <= time) low = mid;
    else high = mid - 1;
  }
  return frames[low];
}

export function grainAt(grain, delta, sampleRate, valid) {
  const age = grain.age + Math.max(0, delta) * sampleRate;
  if (!valid || age >= grain.duration) return null;
  const position = grain.position + Math.max(0, delta) * sampleRate * grain.rate / valid;
  return {
    ...grain,
    position: ((position % 1) + 1) % 1,
    envelope: 0.5 - 0.5 * Math.cos(2 * Math.PI * age / (grain.duration - 1)),
  };
}

export function sprayRegions(position, radius) {
  if (radius >= 0.5) return [[0, 1]];
  const low = position - radius, high = position + radius;
  if (low < 0) return [[0, high], [1 + low, 1]];
  if (high > 1) return [[low, 1], [0, high - 1]];
  return [[low, high]];
}
