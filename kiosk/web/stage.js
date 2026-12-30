// The live mirror: the camera picture (or a drawn stand-in), with the lit-up spot on top. Pictures never leave this page
// except for opt-in face recognition, which goes only to the kiosk's own program.
import { SPOT_NAMES, findSpots, spotAt, standIn } from "./spots.js";

const canvas = document.getElementById("stage"), g = canvas.getContext("2d"), video = document.getElementById("camera");
const still = matchMedia("(prefers-reduced-motion: reduce)");
export const stage = { spot: null, label: "", picked: null, mode: "stand-in", onPick: null, floor: 0.6, arrow: false, sending: false };
let tracker = null, spots = {}, points = null, camera = null, lastSeen = 0;

const css = (name) => getComputedStyle(document.documentElement).getPropertyValue(name).trim();
const C = { amber: css("--mark"), ink: css("--mark-ink"), teal: css("--teal") };

export async function useCamera() {
  camera = await navigator.mediaDevices.getUserMedia({ video: { width: { ideal: 1280 }, height: { ideal: 720 }, facingMode: "user" }, audio: false });
  video.srcObject = camera;
  await video.play();
  camera.getVideoTracks()[0].addEventListener("ended", stopCamera);
  stage.mode = "outline";
  try {  // the body tracker is an optional download: see README.md
    const { FilesetResolver, PoseLandmarker } = await import("./vendor/tasks-vision/vision_bundle.mjs");
    const files = await FilesetResolver.forVisionTasks("/vendor/tasks-vision/wasm");
    tracker = await PoseLandmarker.createFromOptions(files, { baseOptions: { modelAssetPath: "/vendor/pose_landmarker_lite.task" }, runningMode: "VIDEO", numPoses: 1 });
    stage.mode = "tracking";
  } catch { tracker = null; }
}
export function stopCamera() {
  camera?.getTracks().forEach((t) => t.stop());
  camera = null; video.srcObject = null; tracker = null; stage.mode = "stand-in";
}
export const cameraStream = () => camera ?? canvas.captureStream(20);
export function snapshot() {
  const c = document.createElement("canvas");
  c.width = 640; c.height = camera ? Math.round(640 * video.videoHeight / video.videoWidth) : 360;
  c.getContext("2d").drawImage(camera ? video : canvas, 0, 0, c.width, c.height);
  return new Promise((done) => c.toBlob(done, "image/jpeg", 0.9));
}
export function light(spot, label) { stage.spot = spot && spot !== "none" ? spot : null; stage.label = label ?? SPOT_NAMES[spot] ?? ""; }

function drawStandIn(p, W, H, outline) {
  const at = (i) => [p[i].x * W, p[i].y * H], w = Math.hypot(at(11)[0] - at(12)[0], at(11)[1] - at(12)[1]);
  const line = (ids, width, color) => {
    g.beginPath(); ids.forEach((i, n) => (n ? g.lineTo(...at(i)) : g.moveTo(...at(i))));
    g.lineWidth = width; g.strokeStyle = color; g.lineCap = g.lineJoin = "round"; g.stroke();
  };
  const torso = (grow) => {
    const [a, b, c, d] = [at(12), at(11), at(23), at(24)];
    g.beginPath(); g.moveTo(a[0], a[1]); g.lineTo(b[0], b[1]); g.lineTo(c[0], c[1]); g.lineTo(d[0], d[1]); g.closePath();
    g.lineJoin = "round"; g.lineWidth = w * 0.2 + grow; g.stroke(); g.fill();
  };
  const head = (grow) => { const [x, y] = at(0); g.beginPath(); g.ellipse(x, y - w * 0.09, w * 0.235 + grow, w * 0.31 + grow, 0, 0, 7); };
  if (outline) {  // one soft shape to stand inside
    g.save(); g.globalAlpha = 0.32;
    for (const [ids, width] of [[[12, 14, 16], w * 0.24], [[11, 13, 15], w * 0.24], [[24, 26, 28], w * 0.36], [[23, 25, 27], w * 0.36]]) line(ids, width, C.teal);
    g.fillStyle = g.strokeStyle = C.teal; torso(0); head(0); g.fill(); g.restore();
    return;
  }
  const skin = "#b98a6b", skin2 = "#a97b5d", shirt = "#4f6f72", sleeve = "#47656a", jeans = "#2c3a44", hair = "#2f2622";
  line([24, 26, 28], w * 0.36, jeans); line([23, 25, 27], w * 0.36, jeans);
  g.fillStyle = skin2; g.beginPath(); const n = at(0), sh = [(at(11)[0] + at(12)[0]) / 2, at(11)[1]];
  g.moveTo(n[0] - w * 0.13, n[1]); g.lineTo(n[0] + w * 0.13, n[1]); g.lineTo(sh[0] + w * 0.17, sh[1] - w * 0.06); g.lineTo(sh[0] - w * 0.17, sh[1] - w * 0.06); g.fill();
  g.fillStyle = g.strokeStyle = shirt; torso(0);
  for (const [s, e, h] of [[12, 14, 16], [11, 13, 15]]) {
    line([s, e, h], w * 0.2, skin2);
    const [x, y] = at(h), [a, b] = at(h + 4);
    g.fillStyle = skin2; g.beginPath(); g.ellipse((x * 2 + a) / 3, (y * 2 + b) / 3 + w * 0.03, w * 0.1, w * 0.17, 0, 0, 7); g.fill();
  }
  for (const [s, e] of [[12, 14], [11, 13]]) {  // short sleeves, so the upper arm shows
    const a = at(s), b = at(e), t = 0.24;
    g.beginPath(); g.moveTo(a[0], a[1] + w * 0.02); g.lineTo(a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t); g.lineWidth = w * 0.27; g.strokeStyle = sleeve; g.stroke();
  }
  g.fillStyle = skin; g.beginPath(); g.ellipse(sh[0], sh[1] - w * 0.13, w * 0.17, w * 0.1, 0, 0, 7); g.fill();
  g.fillStyle = hair; head(w * 0.035); g.fill();
  g.fillStyle = skin; g.beginPath(); g.ellipse(n[0], n[1] - w * 0.035, w * 0.215, w * 0.27, 0, 0, 7); g.fill();
  g.fillStyle = hair; g.beginPath(); g.ellipse(n[0], n[1] - w * 0.3, w * 0.21, w * 0.09, 0, 0, 7); g.fill();
  g.fillStyle = "#2b211d";
  for (const i of [2, 5]) { const [x, y] = at(i); g.beginPath(); g.ellipse(x, y, w * 0.02, w * 0.026, 0, 0, 7); g.fill(); }
  g.strokeStyle = "#8a5d47"; g.lineWidth = w * 0.018; g.beginPath(); const m = [(at(9)[0] + at(10)[0]) / 2, at(9)[1]]; g.arc(m[0], m[1] - w * 0.05, w * 0.075, 0.5, Math.PI - 0.5); g.stroke();
}

function mark(s, name, label, W, H, t) {
  const beat = still.matches ? 0 : (Math.sin(t * 3.2) + 1) / 2, u = W / 100, floor = H * stage.floor;
  g.save(); g.lineCap = "round";
  if (s.y > floor - u * 3) {  // off the bottom of the visible picture
    g.fillStyle = C.amber; g.beginPath(); g.moveTo(s.x - u * 3, floor - u * 12); g.lineTo(s.x + u * 3, floor - u * 12); g.lineTo(s.x, floor - u * 8); g.fill();
    pill(`${label}: lower down`, W / 2, floor - u * 17, W, "center"); g.restore(); return;
  }
  const side = s.x > W / 2 ? 1 : -1;
  if (name === "upper_arm") {  // a cuff-shaped band around the arm
    g.translate(s.x, s.y); g.rotate(s.angle);
    g.beginPath(); g.roundRect(-s.len / 2, -s.r * 0.78, s.len, s.r * 1.56, s.r * 0.25);
    g.globalAlpha = 0.34 + beat * 0.22; g.fillStyle = C.amber; g.fill(); g.globalAlpha = 1; g.lineWidth = u * 0.7; g.strokeStyle = C.amber; g.stroke();
    g.setTransform(1, 0, 0, 1, 0, 0);
  } else {
    g.beginPath(); g.arc(s.x, s.y, s.r, 0, 7); g.globalAlpha = 0.24 + beat * 0.2; g.fillStyle = C.amber; g.fill();
    g.globalAlpha = 1; g.lineWidth = u * 0.7; g.strokeStyle = C.amber; g.stroke();
    if (!still.matches) { g.globalAlpha = 1 - beat; g.lineWidth = u * 0.35; g.beginPath(); g.arc(s.x, s.y, s.r * (1.1 + beat * 0.45), 0, 7); g.stroke(); g.globalAlpha = 1; }
  }
  // A short line out to its label, always on the side with more room.
  const x1 = s.x + side * s.r * (name === "upper_arm" ? 0.62 : 1.0), x2 = Math.min(W - u * 4, Math.max(u * 4, s.x + side * (s.r + u * 7))), y2 = Math.max(H * 0.14, s.y - s.r - u * 9);
  if (s.y - s.r - u * 9 < H * 0.14) {  // no room above, so the label goes beside it
    const x = s.x + side * (s.r + u * 7), y = s.y - s.r * 0.2;
    g.beginPath(); g.moveTo(s.x + side * s.r, y); g.lineTo(x, y); g.lineWidth = u * 0.45; g.strokeStyle = C.amber; g.stroke();
    pill(label, x, y + u * 3.3, W, side > 0 ? "start" : "end"); g.restore(); return;
  }
  g.beginPath(); g.moveTo(x1, s.y - s.r * (name === "upper_arm" ? 0.62 : 0.2)); g.lineTo(x2, y2); g.lineWidth = u * 0.45; g.strokeStyle = C.amber; g.stroke();
  pill(label, x2, y2, W, side > 0 ? "right" : "left"); g.restore();
}
function pill(text, x, y, W, align) {
  const u = W / 100; g.font = `600 ${u * 3.5}px system-ui, "Segoe UI", sans-serif`;
  const w = g.measureText(text).width + u * 5, h = u * 6.6;
  let left = align === "start" ? x : align === "end" ? x - w : align === "right" ? x - w * 0.7 : align === "left" ? x - w * 0.3 : x - w / 2;
  left = Math.min(W - w - u * 2.5, Math.max(u * 2.5, left));
  g.fillStyle = C.amber; g.beginPath(); g.roundRect(left, y - h, w, h, h / 2); g.fill();
  g.fillStyle = C.ink; g.textBaseline = "middle"; g.textAlign = "left"; g.fillText(text, left + u * 2.5, y - h / 2 + u * 0.15);
}

function frame(now) {
  requestAnimationFrame(frame);
  if (document.body.dataset.stage === "off" && !stage.sending) return;
  const box = canvas.getBoundingClientRect(), k = Math.min(devicePixelRatio, 1080 / box.width);
  const W = Math.round(box.width * k), H = Math.round(box.height * k), t = now / 1000;
  if (canvas.width !== W || canvas.height !== H) { canvas.width = W; canvas.height = H; }
  if (camera && video.videoWidth) {
    // Fill the tall screen from the wide camera, mirrored
    const s = Math.max(W / video.videoWidth, H / video.videoHeight), w = video.videoWidth * s, h = video.videoHeight * s, x0 = (W - w) / 2, y0 = (H - h) / 2;
    g.save(); g.translate(W, 0); g.scale(-1, 1); g.drawImage(video, x0, y0, w, h); g.restore();
    if (tracker) {
      const found = tracker.detectForVideo(video, now).landmarks[0];
      if (found) { points = found.map((q) => ({ x: W - (x0 + q.x * w), y: y0 + q.y * h })); lastSeen = now; } else if (now - lastSeen > 700) points = null;
    } else {
      const p = standIn(0, W / H).map((q) => ({ x: 1 - q.x, y: q.y }));
      drawStandIn(p, W, H, true); points = p.map((q) => ({ x: q.x * W, y: q.y * H }));
    }
  } else {
    const sky = g.createLinearGradient(0, 0, 0, H); sky.addColorStop(0, "#3d4a49"); sky.addColorStop(1, "#27302f"); g.fillStyle = sky; g.fillRect(0, 0, W, H);
    g.fillStyle = "#ffffff0a"; g.fillRect(W * 0.7, H * 0.05, W * 0.22, H * 0.3); g.fillStyle = "#00000022"; g.fillRect(0, H * 0.78, W, H);
    const p = standIn(still.matches ? 0 : t, W / H).map((q) => ({ x: 1 - q.x, y: q.y }));
    drawStandIn(p, W, H, false); points = p.map((q) => ({ x: q.x * W, y: q.y * H }));
  }
  spots = points ? findSpots(points) : {};
  if (stage.arrow) {  // points at the real button on the right side of the box. 0.41 is its height in the 3D model.
    const u = W / 100, y = H * 0.41, x = W - u * 3 - (still.matches ? 0 : (Math.sin(t * 5) + 1) * u);
    g.strokeStyle = C.amber; g.lineWidth = u * 2.4; g.lineCap = g.lineJoin = "round";
    g.beginPath(); g.moveTo(x - u * 26, y); g.lineTo(x, y); g.moveTo(x - u * 7, y - u * 7); g.lineTo(x, y); g.lineTo(x - u * 7, y + u * 7); g.stroke();
    pill("Press the button here", W - u * 20, y - u * 10, W, "center");
  }
  if (stage.spot && spots[stage.spot]) mark(spots[stage.spot], stage.spot, stage.label, W, H, t);
}
requestAnimationFrame(frame);

canvas.addEventListener("click", (e) => {
  if (!stage.onPick) return;
  const b = canvas.getBoundingClientRect(), k = canvas.width / b.width;
  const s = spotAt(spots, (e.clientX - b.left) * k, (e.clientY - b.top) * k);
  if (s) stage.onPick(s);
});
