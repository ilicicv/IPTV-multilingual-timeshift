// WebSocket client (ARCH-19): session token from the URL fragment,
// reconnection every 1 s, state.get after every connection, matching of
// accepted / completed to the command id.
"use strict";

class ApiClient {
  constructor(onSnapshot, onEvent) {
    this.onSnapshot = onSnapshot;
    this.onEvent = onEvent;
    this.pending = new Map();  // id -> callback(completed payload)
    this.n = 0;
    this.ws = null;
    this.token = (location.hash.match(/token=([0-9a-f]+)/) || [])[1] || "";
    this.connect();
  }

  connect() {
    const ws = new WebSocket(`ws://${location.host}/ws`);
    this.ws = ws;
    ws.onopen = () => {
      this.send("session.auth", { token: this.token }, (p) => {
        if (p.success) this.send("state.get", {}, (s) => this.onSnapshot(s));
      });
    };
    ws.onmessage = (ev) => {
      let m;
      try { m = JSON.parse(ev.data); } catch (e) { return; }
      if (m.type === "accepted") return;
      if (m.type === "completed") {
        const cb = this.pending.get(m.id);
        this.pending.delete(m.id);
        if (cb) cb(m.payload);
        return;
      }
      this.onEvent(m.type, m.payload, m.id);
    };
    ws.onclose = () => {
      this.pending.clear();
      setTimeout(() => this.connect(), 1000);
    };
  }

  // One command per key press (TR-40); `cb` gets the completed payload.
  send(type, payload, cb) {
    if (!this.ws || this.ws.readyState !== WebSocket.OPEN) return false;
    const id = `c-${++this.n}`;
    if (cb) this.pending.set(id, cb);
    this.ws.send(JSON.stringify({ id, type, payload: payload || {} }));
    return true;
  }
}
