// SPDX-License-Identifier: GPL-3.0-only
import test from "node:test";
import assert from "node:assert/strict";
import { frameAt, grainAt, sprayRegions, valueText } from "../preview/model.mjs";

test("frame lookup never selects future telemetry", () => {
  const frames = [{t: 0}, {t: 0.05}, {t: 0.1}];
  assert.equal(frameAt(frames, 0.049), frames[0]);
  assert.equal(frameAt(frames, 0.05), frames[1]);
  assert.equal(frameAt(frames, 9), frames[2]);
});

test("grain projection wraps in both directions and expires", () => {
  const grain = {position: 0.99, rate: 1, age: 0, duration: 100};
  assert.ok(Math.abs(grainAt(grain, 0.02, 100, 100).position - 0.01) < 1e-9);
  assert.ok(Math.abs(grainAt({...grain, position: 0.01, rate: -1}, 0.02, 100, 100).position - 0.99) < 1e-9);
  assert.equal(grainAt(grain, 1, 100, 100), null);
  assert.equal(grainAt(grain, 0, 100, 0), null);
});

test("spray shading follows wrapped source region", () => {
  assert.deepEqual(sprayRegions(0.5, 0.1), [[0.4, 0.6]]);
  assert.equal(sprayRegions(0.95, 0.1).length, 2);
  assert.equal(sprayRegions(0.05, 0.1).length, 2);
  assert.deepEqual(sprayRegions(0.5, 1), [[0, 1]]);
});

test("parameter values retain meaningful units", () => {
  assert.equal(valueText("mix", {mix: 0.8}), "80%");
  assert.equal(valueText("rate", {rate: -0.5}), "-0.5×");
});
