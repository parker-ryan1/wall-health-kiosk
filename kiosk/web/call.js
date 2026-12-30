// Both ends of a family video call. Picture and sound go straight between the two browsers, encrypted.
export function call({ end, code, stream, onStream, onNote }) {
  const ws = new WebSocket(`${location.protocol === "https:" ? "wss" : "ws"}://${location.host}/callws/${code}/${end}`);
  const pc = new RTCPeerConnection();  // no outside servers, so both must be on the home network
  const waiting = [];
  const say = (m) => ws.readyState === 1 && ws.send(JSON.stringify(m));
  stream.getTracks().forEach((t) => pc.addTrack(t, stream));
  pc.ontrack = (e) => onStream(e.streams[0]);
  pc.onicecandidate = (e) => e.candidate && say({ type: "ice", ice: e.candidate });
  pc.onconnectionstatechange = () => { if (pc.connectionState === "connected") onNote("Connected."); if (pc.connectionState === "failed") onNote("The two devices can't reach each other. Are both on the home network?"); };
  const described = async (d) => { await pc.setRemoteDescription(d); for (const c of waiting.splice(0)) await pc.addIceCandidate(c); };
  let order = Promise.resolve();
  ws.onmessage = (e) => { order = order.then(async () => {
    const m = JSON.parse(e.data);
    if (m.type === "joined") { onNote("Connecting…"); await pc.setLocalDescription(await pc.createOffer()); say(pc.localDescription); }
    else if (m.type === "offer") { await described(m); await pc.setLocalDescription(await pc.createAnswer()); say(pc.localDescription); }
    else if (m.type === "answer") await described(m);
    else if (m.type === "ice") pc.remoteDescription ? await pc.addIceCandidate(m.ice) : waiting.push(m.ice);
    else if (m.type === "bye") { onNote("They left the call."); }
  }).catch(() => onNote("The call didn't connect.")); };
  ws.onclose = (e) => { if (e.code === 4403 || e.code === 1006) onNote("That code isn't right, or it has ended."); };
  return () => { ws.close(); pc.close(); };
}

const form = document.getElementById("join");
if (form) form.onsubmit = async (e) => {
  e.preventDefault();
  const note = document.getElementById("note"), box = document.querySelector(".call");
  let stream = new MediaStream();
  try { stream = await navigator.mediaDevices.getUserMedia({ video: true, audio: true }); } catch { note.textContent = "No camera or microphone, so they won't see or hear you."; }
  if (!stream.getTracks().length) {  // something to send, so that the call still sets up both ways
    const c = Object.assign(document.createElement("canvas"), { width: 320, height: 400 }), g = c.getContext("2d");
    setInterval(() => { g.fillStyle = "#0f5f57"; g.fillRect(0, 0, 320, 400); g.fillStyle = "#fff"; g.font = "24px system-ui"; g.textAlign = "center"; g.fillText("No camera", 160, 200); }, 500);
    stream = c.captureStream(2);
  }
  form.hidden = true; box.hidden = false; note.textContent = "Waiting for the kiosk…";
  call({ end: "visitor", code: document.getElementById("code").value, stream, onStream: (s) => (document.getElementById("them").srcObject = s), onNote: (t) => (note.textContent = t) });
};
