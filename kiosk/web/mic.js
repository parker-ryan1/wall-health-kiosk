// Collects microphone samples while the person holds a question. Runs on the audio thread.
registerProcessor("mic", class extends AudioWorkletProcessor {
  process([input]) { if (input[0]) this.port.postMessage(input[0].slice()); return true; }
});
