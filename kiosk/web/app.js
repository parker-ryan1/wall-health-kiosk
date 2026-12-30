import { cameraStream, light, snapshot, stage, stopCamera, useCamera } from "./stage.js";
import { SPOT_NAMES } from "./spots.js";
import { call } from "./call.js";

const root = document.documentElement, TOKEN = root.dataset.token, DEMO = !!root.dataset.demo;
const $ = (s) => document.querySelector(s), sheet = $("#sheet"), sos = $("#emergency");
const esc = (v) => String(v ?? "").replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);
let S = {}, me = null, screen = "home", flow = {}, talk = [], aloud = !DEMO, endCall = null, shared = false;

// ---- talking to the kiosk's own program ----
async function api(path, body, method) {
  const raw = body instanceof Blob || body instanceof ArrayBuffer;
  const r = await fetch(`/api/${path}`, { method: method ?? (body === undefined ? "GET" : "POST"), body: body === undefined ? undefined : raw ? body : JSON.stringify(body),
    headers: { "x-kiosk": TOKEN, ...(raw ? {} : { "content-type": "application/json" }) } });
  const j = await r.json().catch(() => ({}));
  if (!r.ok) {
    if (r.status === 403 && j.detail === "Reload the page.") location.reload();
    const e = new Error(typeof j.detail === "string" ? j.detail : "That didn't work."); Object.assign(e, { code: j.code, wait: j.wait, status: r.status }); throw e;
  }
  return j;
}
const send = (path, body = {}) => api(path, body);
async function refresh() { try { S = await api("state"); if (S.me === null) me = null; } catch { S.dispenser = null; } drawFrame(); }

function announce(text, speak = true) {
  $("#live").textContent = text;
  if (aloud && speak && window.speechSynthesis) { speechSynthesis.cancel(); speechSynthesis.speak(new SpeechSynthesisUtterance(text)); }
}
const spell = (sec) => { const m = Math.ceil(sec / 60), h = Math.floor(m / 60); return h ? `${h} hour${h > 1 ? "s" : ""}${m % 60 ? ` ${m % 60} min` : ""}` : `${m} minute${m === 1 ? "" : "s"}`; };
const when = (t) => new Date(t * 1000).toLocaleString([], { weekday: "short", hour: "numeric", minute: "2-digit" });
const med = (id) => S.medicines.find((m) => m.id === id);

// ---- drawing ----
/** Puts a screen up. `on` maps a button's data-do to what it does. `cover` hides the mirror. */
function show(name, html, on = {}, { cover = false, spot = null, label, arrow = false } = {}) {
  const same = screen === name, y = sheet.scrollTop;
  screen = name; document.body.dataset.stage = cover ? "off" : "on"; light(spot, label); stage.arrow = arrow;
  sheet.innerHTML = html;
  sheet.onclick = (e) => { const b = e.target.closest("[data-do]"); if (b && !b.disabled) run(() => on[b.dataset.do]?.(b.dataset.arg, b)); };
  sheet.onsubmit = (e) => { e.preventDefault(); run(() => on.submit?.(new FormData(e.target), e.target)); };
  sheet.scrollTop = same ? y : 0;
  if (!same) sheet.focus({ preventScroll: true });
  stage.onPick = null;
  requestAnimationFrame(() => { const a = $("#screen").getBoundingClientRect(), b = sheet.getBoundingClientRect(); stage.floor = cover ? 1 : (b.top - a.top) / a.height; });
  drawFrame();
}
async function run(job) {
  try { await job(); } catch (e) {
    if (e.status === 401) { me = null; await refresh(); return who(); }
    problem(e);
  }
}
function problem(e) {
  sheet.querySelector(".bad.note")?.remove();
  const p = Object.assign(document.createElement("p"), { className: "bad note", textContent: e.message + (e.wait ? ` Try again in ${spell(e.wait)}.` : "") });
  p.setAttribute("role", "alert"); sheet.append(p); p.scrollIntoView({ block: "nearest" }); announce(p.textContent);
}
const btn = (label, act, arg = "", cls = "") => `<button type="button" class="${cls}" data-do="${act}" data-arg="${esc(arg)}">${label}</button>`;

function drawFrame() {
  const d = S.dispenser, now = new Date();
  $("#top").innerHTML = `<div><div class="clock">${now.toLocaleTimeString([], { hour: "numeric", minute: "2-digit" }).replace(/ .M$/, "")}</div><small>${now.toLocaleDateString([], { weekday: "long", month: "long", day: "numeric" })}</small></div>
    <div class="who">${me ? `<b>${esc(me.name)}</b><br>` : ""}<small>${!S.medicines ? "" : !d ? "Dispenser not answering" : d.fault !== "NONE" ? "Dispenser locked: needs an adult" : d.door ? "Service door open" : ""}</small></div>`;
  $("#leave").hidden = !me; $("#home").hidden = screen === "home";
  $("#address").textContent = S.address ? `Tell them you're at: ${S.address}` : "";
}

// ---- emergency: nothing here waits for anything else ----
function emergency(kind) {
  document.querySelectorAll(".numbers div").forEach((n) => n.classList.toggle("now", n.dataset.kind === kind));
  if (!sos.open) sos.showModal();
  const said = { 911: "Call 911 now, on a phone.", poison: "Call Poison Control now, on a phone. The number is 1-800-222-1222.", 988: "You're not alone. Call or text 988 now." }[kind];
  if (said) announce(said);
}
$("#sos").onclick = () => emergency();
$("#sos-close").onclick = () => sos.close();
$("#home").onclick = () => run(home);
$("#leave").onclick = () => run(async () => { await send("logout"); goodbye(); });
function goodbye() { me = null; talk = []; flow = {}; shared = false; endCall?.(); endCall = null; sheet.innerHTML = ""; sos.close(); home(); }

// ---- other people's web pages (a clinic, or MyChart) open above the bottom bar, so Home and I'm done still work ----
let away = null;
function outside(url) {
  closeOutside();
  const f = $("#foot").getBoundingClientRect(), h = Math.round(f.top);
  away = window.open(url, "outside", `popup,left=0,top=0,width=${innerWidth},height=${h}`);
  if (!away) throw new Error("The page couldn't open.");
}
function closeOutside() { try { away?.close(); } catch { /* it has already gone */ } away = null; }

// ---- home ----
async function home() {
  if (["confirm"].includes(screen)) await send("dose/cancel").catch(() => {});
  endCall?.(); endCall = null; flow = {}; closeOutside();
  await refresh();
  const doorOpen = S.dispenser?.door;
  show("home", `<h1>${me ? `Hi, ${esc(me.name)}. What do you need?` : "What do you need?"}</h1>
    <div class="tiles">
      ${btn("<b>Blood pressure and pulse</b><small>About 5 minutes</small>", "bp")}${btn("<b>Temperature</b><small>A few seconds</small>", "temp")}
      ${btn("<b>Get a medicine</b><small>For ages 12 and up</small>", "meds")}${btn("<b>Ask Claude</b><small>AI help, for adults</small>", "ask")}
      ${btn("<b>Video call</b><small>Family or doctor</small>", "video")}${btn("<b>MyChart</b><small>Your record</small>", "chart")}
      ${me ? btn("<b>My history and privacy</b>", "mine", "", "wide") : ""}${doorOpen ? btn("<b>Service: people, stock and settings</b><small>The door is open</small>", "service", "", "wide") : ""}
    </div>`, { bp: () => need(() => measure("bp")), temp: () => need(() => measure("temp")), meds: () => need(medicines), ask: () => need(ask), video: () => need(video), chart: () => need(chart), mine: () => mine(), service: () => service() });
}

// ---- who are you? ----
function need(next) { if (me) return next(); flow.next = next; return who(); }
async function who() {
  const people = S.people ?? [];
  show("who", `<h1>Who's this?</h1>${people.length ? `<div class="tiles">${people.map((p) => btn(`<b>${esc(p.name)}</b><small>${{ child: "Under 12", teen: "12 to 17", adult: "Adult" }[p.group]}</small>`, "pick", p.id)).join("")}</div>`
    : `<p>${S.dispenser ? "Nobody is set up yet. An adult can add people with the service door open." : "The dispenser isn't answering, so nobody can sign in. The Emergency button still works."}</p>`}
    ${S.can?.faces && people.some((p) => p.has_face) ? btn("Recognize me", "face", "", "big") : ""}`,
  { pick: (id) => pin(people.find((p) => p.id === +id)), face: async () => {
    const { person } = await api("face/who", await snapshot()); const p = people.find((x) => x.id === person);
    if (!p) throw new Error("I'm not sure who you are. Please tap your name."); pin(p, true);
  } });
}
function pin(p, seen) {
  askPin("pin", seen ? `Hi, ${p.name}. Enter your PIN` : `${p.name}, enter your PIN`, async (code) => {
    me = await send("login", { person: p.id, pin: code }); S.me = p.id;
    const next = flow.next ?? home; flow = {}; await next();
  });
}
/** A number pad. The PIN is sent once and never kept. */
function askPin(name, title, done, extra = "") {
  let code = "";
  const draw = () => { sheet.querySelector(".dots").innerHTML = "<i></i>".repeat(code.length); sheet.querySelector("[data-do=ok]").disabled = code.length < 4; };
  show(name, `<h1>${esc(title)}</h1>${extra}<div class="dots" aria-label="PIN digits entered"></div>
    <div class="pad">${[1, 2, 3, 4, 5, 6, 7, 8, 9].map((n) => btn(n, "n", n)).join("")}${btn("Clear", "wipe", "", "quiet")}${btn(0, "n", 0)}${btn("OK", "ok", "", "go")}</div>`,
  { n: (n) => { if (code.length < 8) code += n; draw(); }, wipe: () => { code = ""; draw(); }, ok: async () => { const c = code; code = ""; draw(); sheet.querySelector(".bad.note")?.remove(); await done(c); } }, { cover: true });
  draw();
}

// ---- blood pressure and temperature ----
/** The basic thermometer goes under the tongue. One that sends its readings is a forehead type. */
const tempSpot = () => (S.sends?.temp ? "forehead" : "mouth");
async function measure(kind) {
  const bp = kind === "bp";
  show(kind, bp ? `<h1>Put the cuff on your bare left arm</h1><p>Open the panel under the screen. The cuff is on the left and the monitor on the right.</p>
      <ul class="signs"><li>Lower edge about an inch above your elbow, tube toward your hand</li><li>Sit down, feet flat, arm resting level with your heart</li><li>Rest for 5 minutes, and don't talk while it measures</li></ul>
      <p class="soft">Don't use an arm with a drip, a dialysis fistula, a wound, or on the side of breast surgery. If you're pregnant or have an uneven heartbeat, ask your doctor if this monitor suits you.</p>`
    : !S.sends?.temp ? `<h1>Put the tip under your tongue</h1><p>The thermometer is in the small cup on the right side. Press its button first, then close your lips around it, not your teeth, until it beeps.</p>
      <ul class="signs"><li>Clean it with soap and lukewarm water or rubbing alcohol, before and after</li><li>Wait 30 minutes after eating or drinking</li><li>Ibuprofen and acetaminophen can hide a fever for about 6 hours</li></ul>
      <p class="soft">Use this one only in the mouth. Don't use it this way for a small child who can't hold it still under their tongue.</p>`
    : `<h1>Point it at the middle of your forehead</h1><p>The thermometer hangs on the right side. Hold it about an inch away and press its button.</p><p class="soft">Wipe off sweat first, and wait 15 minutes if you've just been outside or exercising.</p>`,
  { start: async () => {
    if (!S.sends?.[kind]) return bp ? typeBp() : typeTemp();
    show(kind, `<h1>${bp ? "Press Start on the monitor" : "Press the thermometer's button"}</h1><p>${bp ? "Keep still and quiet. The reading will show up here." : "The reading will show up here."}</p><div class="bar"><i></i></div>`, {}, { spot: bp ? "upper_arm" : tempSpot() });
    try { result(await send(`measure/${kind}`)); } catch (e) { if (screen !== kind) return; if (e.status === 401) throw e; await measure(kind); problem(e); }
  } }, { spot: bp ? "upper_arm" : tempSpot() });
  sheet.insertAdjacentHTML("beforeend", btn("I'm ready", "start", "", "go big"));
}
/** For a monitor that can't send its reading: big keys, one number at a time. */
const typeBp = () => {
  const r = {};
  const next = (key, title, help, min, max, then) => askNumber("bp", title, help, { min, max }, async (n) => { r[key] = n; await then(); });
  next("sys", "Press Start on the monitor, then type the top number", "Keep still and quiet until it finishes. The top number is the biggest one.", 50, 300, () =>
    next("dia", "Now the middle number", "It's marked DIA.", 20, 200, () =>
      next("pulse", "And the pulse", "It's the bottom number, with a heart beside it.", 25, 250, async () => result(await send("typed/bp", r)))));
};
const typeTemp = () => askNumber("temp", "When it beeps, type the temperature", "In °F, such as 98.6. Then clean it and put it back in its case.", { min: 86, max: 113, tenths: true }, async (f) => result(await send("typed/temp", { f })));
function askNumber(name, title, help, { min, max, tenths = false }, done) {
  let text = "";
  const value = () => Number(text), draw = () => { sheet.querySelector(".typed").textContent = text || "\u2013"; sheet.querySelector("[data-do=ok]").disabled = !(text && value() >= min && value() <= max); };
  show(name, `<h1>${title}</h1><p>${help}</p><div class="reading typed" aria-live="polite"></div>
    <div class="pad">${[1, 2, 3, 4, 5, 6, 7, 8, 9].map((n) => btn(n, "n", n)).join("")}${tenths ? btn(".", "n", ".") : btn("Clear", "wipe", "", "quiet")}${btn(0, "n", 0)}${btn("OK", "ok", "", "go")}</div>${tenths ? btn("Clear", "wipe", "", "quiet") : ""}`,
  { n: (c) => { if (tenths ? /^\d{0,3}(\.\d?)?$/.test(text + c) : text.length < 3) text += c; draw(); }, wipe: () => { text = ""; draw(); },
    ok: async () => { sheet.querySelector(".bad.note")?.remove(); await done(value()); } }, { cover: true });
  draw();
}
function result(r) {
  if (!me) return;
  const a = r.advice, big = r.kind === "bp" ? `${r.sys}/${r.dia} <small>mmHg</small>` : `${r.f} <small>°F (${r.c} °C)</small>`;
  show("result", `<div class="reading">${big}</div>${r.pulse ? `<h2>Pulse: ${r.pulse} beats a minute</h2>` : ""}${r.notes?.length ? `<p class="warn">The monitor says ${esc(r.notes.join(", and "))}. Measure again.</p>` : ""}
    <p class="${{ ok: "fine", watch: "warn", urgent: "bad" }[a.level]}">${esc(a.text)}</p>
    <p class="soft">This is a home reading, not a diagnosis.${r.saved ? " Saved to your history." : " Not saved."}</p>
    ${a.level === "urgent" ? btn("Show emergency numbers", "sos", "", "go big") : ""}
    <div class="row">${btn("Measure again", "again", "", "grow")}${me.group === "adult" ? btn("Ask Claude about it", "ask", "", "grow") : ""}</div>`,
  { sos: () => emergency("911"), again: () => measure(r.kind), ask: () => { shared = true; return ask(); } }, { spot: r.kind === "bp" ? "upper_arm" : tempSpot(), label: r.kind === "bp" ? `${r.sys}/${r.dia}` : `${r.f} °F` });
  announce(`${r.kind === "bp" ? `${r.sys} over ${r.dia}` : `${r.f} degrees`}. ${a.text}`);
}

// ---- medicine: the screen only asks. The dispenser's own controller decides. ----
async function medicines() {
  await refresh();
  if (me.group === "child") return show("meds", `<h1>Ask a grown-up</h1><p>This kiosk never gives medicine to anyone under 12, even if a grown-up says yes. Children's doses depend on age and weight, so a doctor or pharmacist needs to help.</p>`);
  const last = Object.fromEntries(me.doses.map((d) => [d.med, d]).reverse());
  show("meds", `<h1>Which medicine?</h1><div class="list">${S.medicines.filter((m) => m.fitted).map((m) => `<button type="button" data-do="med" data-arg="${m.id}" ${m.stock ? "" : "disabled"}><span><b>${m.name}</b> <small>${m.brand}</small><br><small>${m.for}</small></span>
    <small class="left">${!m.stock ? "Run out" : last[m.id] ? `Last: ${when(last[m.id].at)}` : ""}</small></button>`).join("")}</div>${btn("I took something that isn't from this kiosk", "other", "", "big")}`,
  { med: (id) => { flow = { med: +id, answers: {} }; questions(); }, other: elsewhere }, { cover: true });
}
function questions() {
  const m = med(flow.med), a = flow.answers, all = m.questions.every((q) => a[q.bit] !== undefined), yes = m.questions.some((q) => a[q.bit]);
  show("questions", `<h1>${m.name}</h1><p>${m.dose}. ${m.for}.</p>${m.questions.map((q) => `<div class="question"><h2>${esc(q.text)}</h2>${q.list.length ? `<ul class="signs">${q.list.map((x) => `<li>${esc(x)}</li>`).join("")}</ul>` : ""}
    <div class="pair"><button type="button" data-do="no" data-arg="${q.bit}" aria-pressed="${a[q.bit] === false}">No</button><button type="button" data-do="yes" data-arg="${q.bit}" aria-pressed="${a[q.bit] === true}">Yes</button></div></div>`).join("")}
    ${yes ? `<p class="bad">Don't take this until you've checked with a doctor or pharmacist.${a[4] ? " If you feel very unwell, press Emergency." : ""}</p>` : ""}
    ${btn("Continue", "next", "", "go big").replace("<button", `<button ${all && !yes ? "" : "disabled"}`)}`,
  { yes: (b) => { a[b] = true; questions(); }, no: (b) => { a[b] = false; questions(); }, next: () => (me.group === "teen" ? approver() : confirmPin()) }, { cover: true });
}
function approver() {
  show("approver", `<h1>An adult needs to approve this</h1><p>${esc(me.name)} is asking for ${med(flow.med).name.toLowerCase()}. Which adult is here?</p><div class="tiles">${S.people.filter((p) => p.group === "adult").map((p) => btn(`<b>${esc(p.name)}</b>`, "pick", p.id)).join("")}</div>`,
    { pick: (id) => { flow.approver = +id; askPin("approve", `${S.people.find((p) => p.id === +id).name}, enter your PIN to approve`, (c) => { flow.approverPin = c; confirmPin(); }); } });
}
function confirmPin() {
  const m = med(flow.med), bits = m.questions.reduce((n, q) => n | q.bit, 0);
  askPin("dose-pin", `${me.name}, enter your PIN again`, async (code) => {
    const { approver: who2, approverPin } = flow; delete flow.approverPin;
    try { await send("dose", { med: m.id, answered: bits, yes: 0, pin: code, approver: who2 ?? null, approver_pin: approverPin ?? null }); } catch (e) {
      if (e.code === "PIN_WRONG" && who2 === undefined) throw e;
      return refusedDose(e);
    }
  }, `<p>For one dose of ${m.name.toLowerCase()}: ${m.dose}.</p>`);
}
function refusedDose(e) {
  const m = med(flow.med);
  show("refused", `<h1>Not right now</h1><p class="bad">${esc(e.message ?? e.text)}</p>${e.wait ? `<h2>You can ask again in ${spell(e.wait)}.</h2>` : ""}<p>If you still feel unwell, call your doctor or a pharmacist. Don't take more from another bottle.</p>${btn("Other medicines", "back", m?.id, "big")}`,
    { back: medicines });
  announce(e.message ?? e.text);
}
function onDispenser(ev) {
  const mine = me && ev.person === me.id, m = S.medicines && ev.med ? med(ev.med) : null;
  if (ev.what === "CONFIRM" && mine) {
    show("confirm", `<h1>Press the round button on the right side</h1><p>It gives one dose of ${m.name.toLowerCase()}: ${m.dose}. You have 30 seconds.</p><div class="bar"><i></i></div>${btn("Stop", "stop", "", "big")}`, { stop: () => send("dose/cancel") }, { arrow: true });
    announce("Press the round button on the right side to get your medicine.");
  } else if (ev.what === "MOVING" && mine) show("moving", `<h1>One moment…</h1><div class="bar"><i></i></div>`);
  else if (ev.what === "DROPPED" && mine) {
    show("dropped", `<h1>Turn the hatch to get your medicine</h1><p class="fine">Open the panel under the screen. Turn the knob half a turn until the tube drops, then turn it back. ${m.dose}.</p><ul class="signs"><li>Check that the packet says ${m.name.toLowerCase()} before you open it</li><li>${m.take}</li><li>${m.stop}</li></ul>
      <p>Take it now, and don't leave it where a child could reach it. Keep the empty tube for the next refill.</p>${btn("Done", "done", "", "go big")}`, { done: home });
    announce(`Open the panel under the screen, and turn the knob to get your medicine. Then turn it back. ${m.take}`); send("touch");
  } else if (ev.what === "REFUSED" && mine && ["confirm", "moving"].includes(screen)) refusedDose(ev);
  else if (ev.what === "FAULT" || ev.what === "TRAY_LEFT") {
    const left = ev.what === "TRAY_LEFT";
    refresh();
    if (left || ["confirm", "moving"].includes(screen)) show("trouble", left ? `<h1>Check the hatch</h1><p class="bad">Medicine is waiting, or the knob isn't turned all the way back. Please take the medicine out now, so a child can't reach it.</p>`
      : `<h1>The dispenser has stopped</h1><p class="bad">${esc(ev.text)}</p><p>Turn the hatch and look in the tray. If a tube fell, don't take it: give it to the adult who looks after the kiosk. This dose counts as taken, to be on the safe side.</p>`);
    announce(left ? "Please check the hatch, and take out any medicine now." : "The dispenser has stopped, and needs an adult.");
  } else if (ev.what === "LINK_LOST") refresh();
}
function elsewhere() {
  show("elsewhere", `<h1>What did you take?</h1><p>This makes sure the kiosk doesn't give you too much. It can only lower what it gives.</p><form class="list">
    <label>Medicine<select name="med">${S.medicines.map((m) => `<option value="${m.id}">${m.name}</option>`).join("")}</select></label>
    <div class="row"><label class="grow">Tablets<input name="units" type="number" min="1" max="20" value="1" required></label><label class="grow">Hours ago<input name="ago" type="number" min="0" max="24" value="1" required></label></div>
    <p class="soft">Count tablets of the same strength as the kiosk's. If yours were stronger, count more. Not sure? Ask a pharmacist.</p><button class="go big">Next</button></form>`,
  { submit: (f) => askPin("taken-pin", `${me.name}, enter your PIN`, async (pin) => { me = await send("taken", { med: +f.get("med"), units: +f.get("units"), hours_ago: +f.get("ago"), pin }); await medicines(); }) }, { cover: true });
}

// ---- the assistant ----
let heard = "";
async function ask() {
  if (me.group !== "adult") return show("ask", `<h1>This part is for adults</h1><p>Ask a grown-up to help you with it.</p>`);
  if (!me.ask_ai) return show("ask", `<h1>Ask Claude, an AI helper</h1><p>It can explain things in plain words, and light up a spot on your picture. It can make mistakes, it isn't a doctor, and it can't give out medicine.</p>
    <p class="fine">It gets only what you type or say, a spot you tap, and a reading if you choose to share it. It never gets your name, your face, the camera picture, or your profile.</p>${btn("Turn it on", "on", "", "go big")}`,
  { on: async () => { me = await send("consent", { ask_ai: true }); await ask(); } });
  drawAsk();
}
function drawAsk(busy) {
  const last = talk.at(-1), r = me.last_reading ?? null, keep = sheet.querySelector("#q")?.value ?? heard;
  show("ask", `${talk.length ? `<div class="said">${talk.slice(-4).map((t, i, a) => `<p class="${t.mine ? "mine" : ""} ${i === a.length - 1 && !t.mine ? "latest" : ""}">${esc(t.text)}</p>`).join("")}</div>` : `<h1>Ask, or tap where it hurts</h1><p class="soft">For general help, not a diagnosis. In an emergency, press Emergency.</p>`}
    ${busy ? `<div class="bar"><i></i></div>` : ""}${last?.screen && SCREEN_NAMES[last.screen] ? btn(SCREEN_NAMES[last.screen], "open", last.screen, "go big") : ""}
    <form class="list"><textarea id="q" name="q" maxlength="1500" placeholder="${stage.picked ? "What's wrong there?" : "Type your question"}" aria-label="Your question">${esc(keep)}</textarea>
      ${stage.picked ? `<div class="row"><span class="grow">You tapped: <b>${SPOT_NAMES_PLAIN(stage.picked)}</b></span>${btn("Remove", "unpick")}</div>` : ""}
      ${r ? `<label class="switch">Share my last reading (${r.kind === "bp" ? `${r.sys}/${r.dia}` : `${r.f} °F`})<input type="checkbox" name="share" ${shared ? "checked" : ""}></label>` : ""}
      <div class="row">${S.can?.listen ? btn("Speak", "mic", "", "grow") : ""}<button class="go grow" ${busy ? "disabled" : ""}>Ask</button></div></form>`,
  { open: (s) => SCREENS[s]?.(), unpick: () => { stage.picked = null; drawAsk(); }, mic: listen, submit: async (f) => {
    const text = f.get("q").trim() || (stage.picked ? `Something's wrong with my ${SPOT_NAMES_PLAIN(stage.picked)}.` : ""); if (!text) return;
    shared = f.get("share") === "on"; const spot = stage.picked; stage.picked = null; heard = "";
    talk.push({ mine: true, text }); sheet.querySelector("#q").value = ""; drawAsk(true);
    let a;
    try { a = await send("ask", { text, share_reading: shared, spot }); } catch (e) { talk.pop(); if (screen === "ask") { heard = text; sheet.innerHTML = ""; drawAsk(); } throw e; }
    shared = false; if (!me) return;
    if (a.emergency) { talk.push({ text: "This could be an emergency. Use a phone to get help now." }); if (screen === "ask") drawAsk(); return emergency(a.emergency); }
    talk.push({ text: a.reply, screen: a.screen, spot: a.highlight });
    if (screen === "ask") drawAsk();
    if (a.screen === "emergency") emergency("911"); else announce(a.reply);
  } }, { spot: stage.picked ?? (last && !last.mine ? last.spot : null), label: stage.picked ? "Here" : SPOT_NAMES[last?.spot] });
  stage.onPick = (s) => { stage.picked = s; drawAsk(); };
}
const SPOT_NAMES_PLAIN = (s) => s.replace("_", " ");
const SCREEN_NAMES = { blood_pressure: "Measure blood pressure", temperature: "Take a temperature", medicine: "See the medicines", mychart: "Open MyChart", video: "Start a video call" };
const SCREENS = { blood_pressure: () => measure("bp"), temperature: () => measure("temp"), medicine: medicines, mychart: chart, video };

let recording = null;
async function listen(_, b) {
  if (recording) { const r = recording; recording = null; return r(); }
  const finish = async (pcm) => { const { text } = await api("listen", pcm); heard = text; const q = sheet.querySelector("#q"); if (q) q.value = text; };
  if (DEMO) return finish(new ArrayBuffer(2));  // the demo leaves your microphone alone and pretends you spoke
  const stream = await navigator.mediaDevices.getUserMedia({ audio: true }).catch(() => { throw new Error("The microphone is switched off. Its switch is on the right side."); });
  const ctx = new AudioContext({ sampleRate: 16000 }), parts = [];
  await ctx.audioWorklet.addModule("/mic.js");
  const node = new AudioWorkletNode(ctx, "mic"); node.port.onmessage = (e) => parts.push(e.data);
  ctx.createMediaStreamSource(stream).connect(node);
  b.textContent = "Stop and use it"; b.classList.add("go");
  let stop; const timer = setTimeout(() => { if (recording === stop) recording = null; run(stop); }, 20000);
  recording = stop = async () => {
    clearTimeout(timer); stream.getTracks().forEach((t) => t.stop()); await ctx.close();
    b.textContent = "Speak"; b.classList.remove("go");
    const all = new Int16Array(parts.reduce((n, p) => n + p.length, 0)); let at = 0;
    for (const p of parts) for (const v of p) all[at++] = Math.max(-1, Math.min(1, v)) * 32767;
    await finish(all.buffer);
  };
}

// ---- video ----
function video() {
  show("video", `<h1>Who do you want to call?</h1><div class="list">${btn("<span><b>Family</b><br><small>On a phone or computer in your home</small></span>", "family")}${btn("<span><b>Doctor's office</b><br><small>Opens your clinic's own video page</small></span>", "doctor")}</div>`, {
    family: async () => {
      const c = await send("call/start");
      show("call", `<h1>On the other phone, open</h1><p><b>${esc(c.url)}</b></p><p>and enter this code. It works for 15 minutes.</p><div class="code">${c.code.replace(/(....)/, "$1 ")}</div><div class="call" hidden><video id="them" autoplay playsinline></video></div><p id="note" role="status">Waiting for them to join…</p>${btn("End call", "end", "", "big")}`,
        { end: async () => { endCall?.(); endCall = null; await send("call/end"); video(); } }, { cover: true });
      const stream = new MediaStream(cameraStream().getVideoTracks());
      if (!DEMO) (await navigator.mediaDevices.getUserMedia({ audio: true }).catch(() => null))?.getTracks().forEach((t) => stream.addTrack(t));
      stage.sending = true;
      const hangUp = call({ end: "kiosk", code: c.code, stream, onNote: (t) => { const n = $("#note"); if (n) n.textContent = t; }, onStream: (s) => { const v = $("#them"); if (v) { v.srcObject = s; v.parentElement.hidden = false; } } });
      endCall = () => { stage.sending = false; stream.getAudioTracks().forEach((t) => t.stop()); hangUp(); };
    },
    doctor: () => { if (!S.can.telehealth) throw new Error("No clinic is set up yet. Add its web address in kiosk.env."); outside(S.can.telehealth); },
  });
}

// ---- MyChart ----
async function chart() {
  const c = await api("mychart"), set = (title, list, none) => `<h2>${title}</h2>${list.length ? `<ul class="signs">${list.map((x) => `<li>${esc(x)}</li>`).join("")}</ul>` : `<p class="soft">${none}</p>`}`;
  if (!c.connected) return show("chart", `<h1>See your MyChart record</h1><p>You sign in on your hospital's own page. This kiosk never sees your password, and forgets the connection when you leave.</p>${S.can.mychart ? btn("Go to the sign-in page", "go", "", "go big") : `<p class="warn">MyChart isn't set up yet. The app needs to be registered first.</p>`}`,
    { go: async () => { outside((await send("mychart/start")).url); } });
  const gaps = c.check.filter((b) => !(me.flags >> b & 1));
  show("chart", `<h1>${esc(c.name)}</h1>${gaps.length ? `<div class="warn"><h2>Your kiosk profile may be missing something</h2><ul class="signs">${gaps.map((b) => `<li>${esc(S.flags[b])}</li>`).join("")}</ul><p>The kiosk won't give you medicine until an adult has added it with the service door open.</p></div>` : ""}
    ${set("Medicines", c.medicines, "None listed")}${set("Allergies", c.allergies, "None listed")}${set("Conditions", c.conditions, "None listed")}<p class="soft">Shown from your record just now. Not saved on this kiosk.</p>${btn("Sign out of MyChart", "out", "", "big")}`,
  { out: async () => { await send("mychart/leave"); await chart(); } }, { cover: true });
}

// ---- my history and privacy ----
async function mine() {
  me = await api("me");
  const v = me.vitals.slice(0, 8), d = me.doses.slice(0, 8), sw = (k, t, on) => `<label class="switch"><span>${t}</span><input type="checkbox" data-k="${k}" ${on ? "checked" : ""}></label>`;
  show("mine", `<h1>${esc(me.name)}</h1><div><h2>Medicines from the last two weeks</h2>${d.length ? d.map((x) => `<div class="item"><span>${med(x.med).name}, ${x.units} tablet${x.units > 1 ? "s" : ""}</span><small>${when(x.at)}${{ kiosk: "", elsewhere: ", from home", unsure: ", dispenser stopped" }[x.how]}</small></div>`).join("") : `<p class="soft">None yet</p>`}</div>
    <div><h2>Readings</h2>${v.length ? v.map((x) => `<div class="item"><span>${x.kind === "bp" ? `${x.sys}/${x.dia}, pulse ${x.pulse}` : `${x.f} °F`}</span><small>${when(x.at)}</small></div>`).join("") : `<p class="soft">${me.save_vitals ? "None yet" : "You haven't turned on saving"}</p>`}</div>
    <div><h2>Privacy</h2>${sw("save_vitals", "Save my readings on this kiosk", me.save_vitals)}${me.group === "adult" ? sw("ask_ai", "Let me ask Claude, an AI", me.ask_ai) : ""}${S.can.faces ? sw("face", "Recognize my face, to suggest my name. It stays on this kiosk, and I still need my PIN", me.has_face) : ""}</div>
    ${btn("Delete my readings and face data", "forget", "", "big")}`, { forget: async () => { me = await send("forget"); await mine(); } }, { cover: true });
  sheet.onchange = (e) => run(async () => {
    const k = e.target.dataset.k; if (!k) return;
    try { me = k !== "face" ? await send("consent", { [k]: e.target.checked }) : e.target.checked ? await api("face/learn", await snapshot()) : await send("face/forget"); } catch (err) { e.target.checked = !e.target.checked; throw err; }
  });
}

// ---- service, which the dispenser allows only while its locked door is open ----
async function service(msg = "") {
  const s = await api("service"); await refresh();
  show("service", `<h1>Service</h1>${msg ? `<p class="fine">${esc(msg)}</p>` : ""}${S.dispenser.fault !== "NONE" ? `<div class="bad"><h2>Dispenser locked: ${esc(S.dispenser.fault.toLowerCase().replace(/_/g, " "))}</h2><p>Empty the tray and chute, turn every wheel so its pocket faces up, and count each lane. Then clear it.</p></div>${btn("I've checked it. Clear the lock", "clear", "", "big")}` : ""}
    <div><h2>People</h2>${s.people.map((p) => `<div class="item"><span>${esc(p.name)}, ${p.age}<br><small>Checked ${new Date(p.reviewed * 1000).toLocaleDateString()}</small></span>${btn("Check", "person", p.id)}</div>`).join("")}</div>${s.people.length < 8 ? btn("Add a person", "add", "", "big") : ""}
    <div><h2>Tubes in each lane</h2>${S.medicines.filter((m) => m.fitted).map((m) => `<div class="item"><span>${m.id}. ${m.name}<br><small>${m.dose}</small></span>${btn(`${m.stock} of ${S.tubes}`, "stock", m.id)}</div>`).join("")}</div>
    <form class="list"><label>Home address, for the emergency screen<input name="address" value="${esc(s.address)}" maxlength="200"></label><div class="row"><button class="grow">Save address</button>${btn("Set the clock", "time", "", "grow")}</div></form>`,
  { clear: async () => { await send("service/clear"); await service("Lock cleared."); }, time: async () => { await send("service/time"); await service("Clock set."); }, stock: (id) => stock(med(+id)),
    person: (id) => person(s.people.find((p) => p.id === +id)), add: () => person({ id: [0, 1, 2, 3, 4, 5, 6, 7].find((i) => !s.people.some((p) => p.id === i)), name: "", born: "", flags: 0, doctor_ok: 0, adult: false, fresh: true }),
    submit: async (f) => { await send("service/address", { address: f.get("address") }); await service("Address saved."); } }, { cover: true });
}
const toDate = (n) => (n ? String(n).replace(/(....)(..)(..)/, "$1-$2-$3") : ""), fromDate = (s) => +s.replace(/-/g, "") || 0;
function stock(m) {
  show("stock", `<h1>${m.name}</h1><p>Each tube holds ${m.dose}, in child-resistant sealed packets with their label showing.</p><form class="list"><label>Tubes in the lane now<input name="count" type="number" min="0" max="${S.tubes}" value="${m.stock}" required></label><label>Earliest expiry date<input name="expires" type="date" required></label><label class="switch">I checked the packets: every tube holds exactly ${m.dose}, no more<input type="checkbox" name="checked" required></label><button class="go big">Save</button></form>`,
    { submit: async (f) => { await send("service/stock", { med: m.id, count: +f.get("count"), expires: fromDate(f.get("expires")) }); await service(`${m.name} saved.`); } }, { cover: true });
}
function person(p) {
  show("person", `<h1>${p.fresh ? "Add a person" : esc(p.name)}</h1><form class="list"><label>First name<input name="name" value="${esc(p.name)}" maxlength="30" required></label><label>Birth date<input name="born" type="date" value="${toDate(p.born)}" required></label>
    <label class="switch">Can approve doses for ages 12 to 17<input type="checkbox" name="adult" ${p.adult ? "checked" : ""}></label><label>${p.fresh ? "PIN, 4 to 8 digits" : "New PIN (leave empty to keep the old one)"}<input name="pin" type="password" inputmode="numeric" pattern="\\d{4,8}" autocomplete="new-password" ${p.fresh ? "required" : ""}></label>
    <h2>Tick everything that's true</h2><div class="checks">${S.flags.map((f, i) => `<label><input type="checkbox" name="f${i}" ${p.flags >> i & 1 ? "checked" : ""}>${esc(f)}</label>`).join("")}</div>
    <h2>A doctor or pharmacist has said these are OK for them</h2><p class="soft">Only tick one if they were told so, knowing everything ticked above. It never overrides an allergy or a dose limit.</p><div class="checks">${S.medicines.map((m) => `<label><input type="checkbox" name="d${m.id}" ${p.doctor_ok >> (m.id - 1) & 1 ? "checked" : ""}>${m.name}</label>`).join("")}</div><button class="go big">Save as checked today</button></form>`,
  { submit: async (f) => {
    const bits = (k, n, from) => Array.from({ length: n }, (_, i) => (f.has(k + (i + from)) ? 1 << i : 0)).reduce((a, b) => a | b, 0);
    await send("service/person", { person: p.id, name: f.get("name"), born: fromDate(f.get("born")), flags: bits("f", S.flags.length, 0), doctor_ok: bits("d", 8, 1), adult: f.has("adult"), pin: f.get("pin") || null });
    await service(`${f.get("name")} saved.`);
  } }, { cover: true });
}

// ---- the demo's extra pair of hands ----
function drawDemo() {
  document.body.classList.add("demo");
  const box = $("#demo"), b = (t, a, arg = "", c = "") => `<button type="button" class="${c}" data-a="${a}" data-arg="${arg}">${t}</button>`;
  box.hidden = false;
  box.innerHTML = `<h2>Demo controls</h2><p>These stand in for the parts of the box you'd touch. The dispenser is simulated, but it runs the real controller's rules. Everyone here is made up.</p>
    <p>PINs: Sam 2468 (adult), Riley 1357 (14), Kit 1111 (7), Grandma Jo 9753 (71, takes a blood thinner)</p>
    <h3>Hands</h3><div class="set">${b("Press the side button", "button", "", "go")}${b("Take the tube", "take")}${b("Unlock and open the door", "open")}${b("Close the door", "close")}</div>
    <h3>Time</h3><div class="set">${b("Skip 4 hours", "later")}${b("Skip a day", "tomorrow")}</div>
    <h3>Make something go wrong</h3><div class="set">${b("Wheel jams", "break", "jam")}${b("Tube gets stuck", "break", "nodrop")}${b("Two tubes fall", "break", "two")}${b("Beam sensor fails", "break", "beam")}${b("Someone turns a wheel", "hand")}${b("Back to normal", "break", "none")}</div>
    ${S.sends?.bp ? `<h3>Readings</h3><div class="set">${b("Make them high", "high", "1")}${b("Make them usual", "high", "0")}</div>` : ""}
    <h3>Picture</h3><div class="set">${b("Use my camera", "camera")}${b("Use the drawn person", "nocamera")}${b("Read aloud: off", "aloud")}</div><p>Your camera picture stays in this browser tab.</p><p id="demo-note" role="status"></p>`;
  box.onclick = async (e) => {
    const x = e.target.closest("[data-a]"); if (!x) return;
    const { a, arg } = x.dataset, note = $("#demo-note"); note.textContent = "";
    try {
      if (a === "camera") await useCamera(); else if (a === "nocamera") stopCamera();
      else if (a === "aloud") { aloud = !aloud; x.textContent = `Read aloud: ${aloud ? "on" : "off"}`; if (!aloud) speechSynthesis?.cancel(); }
      else { await api(`demo/${a}?arg=${arg}`, {}); note.textContent = `Done: ${x.textContent.toLowerCase()}`; setTimeout(async () => { if (["open", "close"].includes(a) && ["home", "service"].includes(screen)) home(); else refresh(); }, 150); }
    } catch (err) { note.textContent = err.name === "NotAllowedError" || err.name === "NotFoundError" ? "The camera isn't available." : err.message; }
  };
}

// ---- start ----
function listenForEvents() {
  const ws = new WebSocket(`ws://${location.host}/ws?k=${encodeURIComponent(TOKEN)}`);
  ws.onmessage = (e) => { const m = JSON.parse(e.data); if (m.type === "left") goodbye(); else if (m.type === "mychart") { closeOutside(); if (me) run(chart); } else if (m.type === "dispenser") onDispenser(m.event); };
  ws.onclose = () => setTimeout(async () => { try { await api("state"); listenForEvents(); refresh(); } catch { location.reload(); } }, 1500);
}
let touched = 0;
$("#screen").addEventListener("pointerdown", () => { if (me && Date.now() - touched > 10000) { touched = Date.now(); send("touch").catch(() => {}); } });
if (DEMO) drawDemo(); else useCamera().catch(() => {});  // the shutter, or no camera, just leaves the drawn person
listenForEvents();
setInterval(refresh, 15000);
setInterval(() => { if (away && !away.closed && me) send("touch").catch(() => {}); }, 30000);  // still busy on the clinic's page
await refresh();
if (S.me !== null && S.me !== undefined) me = await api("me").catch(() => null);
if (location.hash === "#mychart" && me) { history.replaceState(null, "", "/"); run(chart); } else home();
