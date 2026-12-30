// Run from the health_kiosk folder: node --test tests/spots.test.mjs
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { test } from "node:test";
import { SPOT_NAMES, findSpots, spotAt, standIn } from "../kiosk/web/spots.js";

const px = (p, W = 1080, H = 1920, mirror = true) => p.map((q) => ({ x: (mirror ? 1 - q.x : q.x) * W, y: q.y * H }));

test("every spot the AI can name has a place and a label", () => {
  const py = readFileSync(new URL("../kiosk/ai.py", import.meta.url), "utf8").match(/^SPOTS = (\[.*\])$/m)[1];
  const names = JSON.parse(py), spots = findSpots(px(standIn()));
  assert.deepEqual(names.sort(), Object.keys(SPOT_NAMES).sort());
  for (const n of names) assert.ok(Number.isFinite(spots[n].x) && spots[n].r > 0, n);
});
test("the cuff sits on the left upper arm, above the elbow", () => {
  const p = px(standIn()), s = findSpots(p).upper_arm;
  assert.ok(s.y > p[11].y && s.y < p[13].y);
  assert.ok(s.x < 540, "a mirror shows your left arm on the left");
  const inch = 0.0254 / 1.7 * (1920 / 0.68), edge = p[13].y - (s.y + s.len / 2);
  assert.ok(edge > -inch && edge < inch * 3, `lower edge is ${edge / inch} inches above the elbow`);
});
test("the forehead is above the eyes and inside the head", () => {
  const p = px(standIn()), s = findSpots(p).forehead;
  assert.ok(s.y < p[2].y && s.y > p[2].y - 120 && Math.abs(s.x - 540) < 20);
});
test("the mouth is below the eyes and above the throat", () => {
  const p = px(standIn()), s = findSpots(p);
  assert.ok(s.mouth.y > p[2].y && s.mouth.y < s.throat.y && Math.abs(s.mouth.x - 540) < 20);
});
test("spots follow the person as they move, grow and turn sideways", () => {
  const a = px(standIn()), b = a.map((q) => ({ x: q.x * 0.5 + 100, y: q.y * 0.5 + 50 })), A = findSpots(a), B = findSpots(b);
  for (const n of Object.keys(A)) { assert.ok(Math.abs(B[n].x - (A[n].x * 0.5 + 100)) < 1e-6); assert.ok(Math.abs(B[n].r - A[n].r * 0.5) < 1e-6); }
});
test("a tap finds the smallest spot under the finger, or nothing", () => {
  const s = findSpots(px(standIn()));
  for (const n of ["forehead", "mouth", "elbow", "wrist", "throat", "belly"]) assert.equal(spotAt(s, s[n].x, s[n].y), n);
  assert.equal(spotAt(s, 5, 5), null);
});
test("no person, no spots", () => { assert.deepEqual(findSpots(null), {}); assert.deepEqual(findSpots([]), {}); });
