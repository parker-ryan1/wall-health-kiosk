// Works out where each spot is on a person, from the 33 body points that the tracker finds.
// Points are {x, y} from 0 to 1 across the camera picture. Everything here is a place to look at, never a finding.
export const SPOT_NAMES = {
  upper_arm: "Cuff goes here", forehead: "Point it here", mouth: "Under your tongue", wrist: "Feel your pulse here", finger: "Fingertip", chest: "Chest", throat: "Throat", belly: "Belly",
  head: "Head", ear: "Ear", shoulder: "Shoulder", elbow: "Elbow", hand: "Hand", hip: "Hip", knee: "Knee", ankle: "Ankle",
};

const mix = (a, b, t) => ({ x: a.x + (b.x - a.x) * t, y: a.y + (b.y - a.y) * t });
const mid = (a, b) => mix(a, b, 0.5);
const far = (a, b) => Math.hypot(a.x - b.x, a.y - b.y);

/** Returns {name: {x, y, r, angle?}} in the same units as the points it was given. */
export function findSpots(p) {
  if (!p || p.length < 33) return {};
  const shoulders = mid(p[11], p[12]), hips = mid(p[23], p[24]), eyes = mid(p[2], p[5]), mouth = mid(p[9], p[10]);
  const w = far(p[11], p[12]) || 0.0001, face = far(eyes, mouth) || w * 0.2;
  const at = (q, r) => ({ x: q.x, y: q.y, r });
  // The left arm is the usual one for a blood pressure cuff. Its lower edge sits about an inch above the elbow.
  const cuff = mix(p[11], p[13], 0.62);
  return {
    upper_arm: { ...at(cuff, w * 0.19), angle: Math.atan2(p[13].y - p[11].y, p[13].x - p[11].x), len: far(p[11], p[13]) * 0.42 },
    forehead: at(mix(mouth, eyes, 1.75), face * 0.62),
    mouth: at(mouth, face * 0.5),
    head: at(mix(mouth, eyes, 1.35), face * 1.9),
    ear: at(p[7], face * 0.6),
    throat: at(mix(shoulders, mouth, 0.36), w * 0.13),
    chest: at(mix(shoulders, hips, 0.28), w * 0.3),
    belly: at(mix(shoulders, hips, 0.74), w * 0.3),
    shoulder: at(p[11], w * 0.2),
    elbow: at(p[13], w * 0.16),
    wrist: at(p[15], w * 0.12),
    hand: at(mid(p[15], p[19]), w * 0.18),
    finger: at(p[19], w * 0.09),
    hip: at(p[23], w * 0.22),
    knee: at(p[25], w * 0.22),
    ankle: at(p[27], w * 0.18),
  };
}

/** Which spot did they touch? The smallest one whose circle, made a little bigger, holds the point. */
export function spotAt(spots, x, y, grow = 1.35) {
  let best = null;
  for (const [name, s] of Object.entries(spots)) if (Math.hypot(s.x - x, s.y - y) < s.r * grow && (!best || s.r < spots[best].r)) best = name;
  return best;
}

/** A standing person seen from the front, for the demo and for the line-yourself-up outline. `t` in seconds makes them breathe and sway. */
export function standIn(t = 0, aspect = 9 / 16) {
  const sway = Math.sin(t * 0.7) * 0.008, breath = Math.sin(t * 1.6) * 0.003;
  // Written in heights, with x measured from the middle, then turned into fractions of the width. The picture isn't mirrored: their left is on the right.
  const q = (x, y, k = 1) => ({ x: 0.5 + (x + sway * k) / aspect, y });
  const p = Array.from({ length: 33 }, () => q(0, 0.2));
  const set = (i, x, y, k) => { p[i] = q(x, y, k); };
  set(0, 0, 0.205, 1.4);
  for (const [i, x] of [[1, 0.013], [2, 0.022], [3, 0.03]]) { set(i, x, 0.18, 1.4); set(i + 3, -x, 0.18, 1.4); }
  set(7, 0.052, 0.195, 1.4); set(8, -0.052, 0.195, 1.4); set(9, 0.014, 0.232, 1.4); set(10, -0.014, 0.232, 1.4);
  set(11, 0.115, 0.335 - breath); set(12, -0.115, 0.335 - breath);
  set(13, 0.152, 0.485 - breath); set(14, -0.152, 0.485 - breath);
  set(15, 0.148, 0.62); set(16, -0.148, 0.62);
  set(17, 0.15, 0.665); set(18, -0.15, 0.665); set(19, 0.14, 0.675); set(20, -0.14, 0.675); set(21, 0.132, 0.65); set(22, -0.132, 0.65);
  set(23, 0.07, 0.66, 0.5); set(24, -0.07, 0.66, 0.5); set(25, 0.075, 0.92, 0.2); set(26, -0.075, 0.92, 0.2);
  set(27, 0.075, 1.17, 0); set(28, -0.075, 1.17, 0);
  for (const i of [29, 31]) set(i, 0.08, 1.2, 0);
  for (const i of [30, 32]) set(i, -0.08, 1.2, 0);
  return p;
}
