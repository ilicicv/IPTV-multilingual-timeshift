// Web UI, ARCH-01 (Model-View-Presenter). Holds no receiver logic: the
// middleware decides whether a command is allowed; the UI sends one command
// per key press (TR-40), keeps a read-only copy of the state and runs only
// presentation timers (banner 5 s, notification 3 s, offset 5 s after a jump).
"use strict";

const $ = (sel, root = document) => root.querySelector(sel);
const show = (el, on) => el.classList.toggle("hidden", !on);
const uilog = (line) => console.info(line);  // forwarded to the receiver log by the Native Shell

// ---------------------------------------------------------------- Model

const model = {
  state: "IDLE", substate: null, reception: null, key: "none",
  service: null, services: [], serviceList: "loading",
  languages: [], audioPid: null, offset: 0,
  volume: { level: 20, muted: false },
  errorCode: null, showReconnecting: false, numberEntry: "",
  epg: null,  // { date, events } of the current day, fetched with epg.get
};

// ---------------------------------------------------------------- Views and presenters

const timers = {};
function later(name, ms, fn) {
  clearTimeout(timers[name]);
  timers[name] = setTimeout(fn, ms);
}

function fmtOffset(s) {
  const v = Math.max(0, Math.round(s));
  return `-${String(Math.floor(v / 60)).padStart(2, "0")}:${String(v % 60).padStart(2, "0")}`;
}
function fmtTime(iso) {
  const d = new Date(iso);
  return `${String(d.getHours()).padStart(2, "0")}:${String(d.getMinutes()).padStart(2, "0")}`;
}

// Message area (centre). Error messages stay until the next user action (FR-62).
const messageView = {
  shownCode: null,
  render() {
    let text = null, spin = false, code = null;
    if (model.errorCode && CATALOG[model.errorCode] && CATALOG[model.errorCode].where === "center" &&
        model.state === "IDLE") {
      text = CATALOG[model.errorCode].text; code = model.errorCode;
    } else if (model.state === "PLAYING" && model.showReconnecting) {
      text = TEXT.reconnecting; spin = true; code = "reconnecting";
    } else if (model.services.length === 0 && model.state === "IDLE" && !keyDialog.open) {
      if (model.serviceList === "unavailable") { text = TEXT.services_unavailable; code = "services_unavailable"; }
      else if (model.key === "entered" || model.key === "valid") { text = TEXT.loading_services; spin = true; code = "loading_services"; }
    }
    const el = $("#message");
    show(el, !!text);
    show($(".spinner", el), spin);
    $(".text", el).textContent = text || "";
    if (code !== this.shownCode) {
      if (this.shownCode) uilog(`MESSAGE hidden code=${this.shownCode}`);
      if (code) uilog(`MESSAGE shown code=${code}`);
      this.shownCode = code;
    }
  },
};

const notification = {
  show(text, ms, code) {
    const el = $("#notification");
    el.textContent = text;
    show(el, true);
    uilog(`MESSAGE shown code=${code}`);
    later("notification", ms, () => { show(el, false); uilog(`MESSAGE hidden code=${code}`); });
  },
};

const banner = {
  visible: false,
  show() {
    const s = model.service;
    if (!s || model.state !== "PLAYING") return;
    const el = $("#banner");
    $(".number", el).textContent = s.number;
    $(".name", el).textContent = s.name;
    for (const [cls, ev] of [["current", s.current_event], ["next", s.next_event]]) {
      $(`.event.${cls} .time`, el).textContent = ev ? fmtTime(ev.start) : "";  // FR-24: empty when unknown
      $(`.event.${cls} .title`, el).textContent = ev ? ev.title : "";
    }
    show(el, true);
    this.visible = true;
    uilog(`BANNER shown service_id=${s.service_id}`);
    later("banner", 5000, () => this.hide());  // FR-23
  },
  hide() {
    if (!this.visible) return;
    clearTimeout(timers.banner);
    show($("#banner"), false);
    this.visible = false;
    uilog(`BANNER hidden service_id=${model.service ? model.service.service_id : "-"}`);
  },
};

const timeshiftView = {
  visible: false,
  live: false,
  // While paused: always; after a jump: 5 s (FR-97); "LIVE" after go live (FR-38, FR-39).
  render(reason) {
    const el = $("#timeshift");
    const playing = model.state === "PLAYING";
    if (!playing) { this.set(false); return; }
    if (model.substate === "PAUSED") {
      clearTimeout(timers.offset);
      this.live = false;
      $(".offset", el).textContent = fmtOffset(model.offset);
      this.set(true);
    } else if (reason === "jump" || reason === "live") {
      this.live = model.substate === "LIVE";
      $(".offset", el).textContent = this.live ? TEXT.live : fmtOffset(model.offset);
      this.set(true);
      later("offset", 5000, () => this.set(false));
    } else if (this.visible && !this.live) {
      $(".offset", el).textContent = fmtOffset(model.offset);
    }
    el.classList.toggle("live", this.live);
  },
  set(on) {
    if (on === this.visible) return;
    this.visible = on;
    show($("#timeshift"), on);
    uilog(`OFFSET ${on ? "shown" : "hidden"}`);
  },
};

const volumeView = {
  render() {
    const el = $("#volume");
    $(".label", el).textContent = model.volume.muted ? "Mute" : `Volume ${model.volume.level}`;
    $(".fill", el).style.width = `${model.volume.muted ? 0 : model.volume.level}%`;
    show(el, true);
    later("volume", 3000, () => show(el, false));
  },
};

const numberView = {
  render() {
    const el = $("#number-entry");
    el.textContent = model.numberEntry;
    show(el, model.numberEntry !== "");
  },
};

// Generic list panel (channel list, language list): arrows move, Enter chooses.
class ListPanel {
  constructor(sel) { this.el = $(sel); this.items = []; this.index = 0; this.open = false; }
  openWith(items, index, onChoose) {
    this.items = items; this.index = Math.max(0, index); this.onChoose = onChoose; this.open = true;
    this.render(); show(this.el, true);
  }
  close() { this.open = false; show(this.el, false); }
  render() {
    const ul = $("ul", this.el);
    ul.innerHTML = "";
    this.items.forEach((it, i) => {
      const li = document.createElement("li");
      li.textContent = it.label;
      if (i === this.index) li.classList.add("sel");
      if (it.current) li.classList.add("current");
      ul.appendChild(li);
    });
    const sel = ul.children[this.index];
    if (sel) sel.scrollIntoView({ block: "nearest" });
  }
  key(k) {
    if (k === "ArrowUp" || k === "ArrowLeft") { this.index = (this.index + this.items.length - 1) % this.items.length; this.render(); }
    else if (k === "ArrowDown" || k === "ArrowRight") { this.index = (this.index + 1) % this.items.length; this.render(); }
    else if (k === "Enter") { const it = this.items[this.index]; this.close(); if (it) this.onChoose(it); }
    else if (k === "Escape" || k === "Backspace") this.close();
    return true;  // panels take the arrow keys (FR-66)
  }
}
const channelList = new ListPanel("#channel-list");
const languageList = new ListPanel("#languages");

// TV guide (FR-45 to FR-48): one row per service, events of the current day on a time axis.
const GUIDE_SPAN = 2 * 3600e3, GUIDE_STEP = 1800e3, GUIDE_SVC_W = 300;
const guide = {
  el: $("#guide"), open: false, row: 0, col: 0, rows: [],
  openGuide() {
    this.open = true;
    show(this.el, true);
    this.build();
    api.send("epg.get", {}, (p) => { if (p.success) { model.epg = p; if (this.open) this.build(); } });
  },
  close() { this.open = false; this.viewStart = null; show(this.el, false); },
  // The grid shows a window of GUIDE_SPAN of the current day (FR-45); it moves so
  // that the selected event stays visible (DECISIONS.md D-38).
  viewStart: null,
  build() {
    const grid = $(".grid", this.el), ruler = $(".ruler", this.el);
    grid.innerHTML = "";
    ruler.innerHTML = "";
    const events = model.epg ? model.epg.events : [];
    $(".date", this.el).textContent = model.epg ? model.epg.date : "";
    const empty = events.length === 0;
    show($(".empty", this.el), empty);  // FR-48
    show($(".details", this.el), !empty);
    show(ruler, !empty);
    if (empty) return;
    const day0 = new Date(); day0.setHours(0, 0, 0, 0);
    const dayStart = day0.getTime(), dayEnd = dayStart + 24 * 3600e3;
    const now = Date.now();
    this.rows = model.services.map((s) => ({
      service: s,
      events: events.filter((e) => e.service_id === s.service_id)
        .filter((e) => { const st = new Date(e.start).getTime(); return st < dayEnd && st + e.duration_s * 1000 > dayStart; })
        .sort((a, b) => new Date(a.start) - new Date(b.start)),
    }));
    if (this.row >= this.rows.length) this.row = 0;
    if (this.col === undefined || !this.current()) this.focusNow();
    this.placeView(dayStart, dayEnd, now);
    const vs = this.viewStart, ve = vs + GUIDE_SPAN;
    const width = grid.clientWidth - GUIDE_SVC_W;
    const x = (t) => GUIDE_SVC_W + ((t - vs) / GUIDE_SPAN) * width;
    // Time ruler: a mark every 30 minutes.
    for (let t = vs; t < ve; t += GUIDE_STEP) {
      const m = document.createElement("div");
      m.className = "mark";
      m.style.left = `${x(t)}px`;
      m.textContent = fmtTime(t);
      ruler.appendChild(m);
    }
    this.rows.forEach((r, ri) => {
      const row = document.createElement("div");
      row.className = "row";
      if (ri === this.row) row.classList.add("sel");
      const name = document.createElement("div");
      name.className = "svc";
      if (model.service && model.service.service_id === r.service.service_id) name.classList.add("playing");
      name.innerHTML = `<span class="num"></span><span class="nm"></span>`;
      $(".num", name).textContent = r.service.number;
      $(".nm", name).textContent = r.service.name;
      row.appendChild(name);
      r.events.forEach((e, ci) => {
        const st = new Date(e.start).getTime(), en = st + e.duration_s * 1000;
        if (en <= vs || st >= ve) return;
        const d = document.createElement("div");
        d.className = "ev";
        if (st <= now && now < en) d.classList.add("now");
        if (ri === this.row && ci === this.col) d.classList.add("sel");
        if (st < vs) d.classList.add("cut");
        const a = Math.max(st, vs), b = Math.min(en, ve);
        d.style.left = `${x(a)}px`;
        d.style.width = `${x(b) - x(a)}px`;
        d.innerHTML = `<div class="t"></div><div class="h"></div>`;
        $(".t", d).textContent = fmtTime(e.start);
        $(".h", d).textContent = e.title;
        row.appendChild(d);
      });
      grid.appendChild(row);
    });
    if (now >= vs && now < ve) {
      const line = document.createElement("div");
      line.className = "now-line";
      line.style.left = `${x(now)}px`;
      line.style.height = `${this.rows.length * grid.firstChild.offsetHeight}px`;
      grid.appendChild(line);
    }
    const sel = grid.children[this.row];
    if (sel) sel.scrollIntoView({ block: "nearest" });
    this.details();
  },
  placeView(dayStart, dayEnd, now) {
    const floor = (t) => dayStart + Math.floor((t - dayStart) / GUIDE_STEP) * GUIDE_STEP;
    const clamp = (t) => Math.min(Math.max(t, dayStart), dayEnd - GUIDE_SPAN);
    if (this.viewStart === null || this.viewStart < dayStart || this.viewStart >= dayEnd)
      this.viewStart = clamp(floor(now) - GUIDE_STEP);
    const e = this.current();
    if (!e) return;
    const st = Math.max(new Date(e.start).getTime(), dayStart);
    if (st < this.viewStart || st >= this.viewStart + GUIDE_SPAN - GUIDE_STEP)
      this.viewStart = clamp(floor(st) - GUIDE_STEP);
  },
  current() { const r = this.rows[this.row]; return r ? r.events[this.col] : null; },
  details() {
    const e = this.current();
    $(".details .title", this.el).textContent = e ? e.title : "";
    $(".details .when", this.el).textContent =
      e ? `${fmtTime(e.start)} – ${fmtTime(new Date(e.start).getTime() + e.duration_s * 1000)}, ${Math.round(e.duration_s / 60)} min` : "";
    $(".details .description", this.el).textContent = e ? e.description || "" : "";
  },
  focusNow() {
    const r = this.rows[this.row];
    if (!r) return;
    const now = Date.now();
    const i = r.events.findIndex((e) => new Date(e.start).getTime() <= now && now < new Date(e.start).getTime() + e.duration_s * 1000);
    this.col = i >= 0 ? i : 0;
  },
  key(k) {
    if (k === "Escape" || k === "Backspace" || k === "g" || k === "G") { this.close(); return true; }
    if (!this.rows.length) return true;
    if (k === "ArrowUp") { this.row = (this.row + this.rows.length - 1) % this.rows.length; this.focusNow(); }
    else if (k === "ArrowDown") { this.row = (this.row + 1) % this.rows.length; this.focusNow(); }
    else if (k === "ArrowLeft") this.col = Math.max(0, this.col - 1);
    else if (k === "ArrowRight") this.col = Math.min(this.rows[this.row].events.length - 1, this.col + 1);
    else if (k === "Enter") {  // FR-47
      const r = this.rows[this.row];
      this.close();
      if (r) userAction(), command("service.select", { service_id: r.service.service_id });
      return true;
    }
    this.build();
    return true;
  },
};

// Key dialog (modal; FR-95, FR-99).
const keyDialog = {
  el: $("#key-dialog"), open: false, value: "", visible: false, error: null,
  openDialog() { this.open = true; this.value = ""; this.error = null; this.render(); show(this.el, true); messageView.render(); },
  close() { this.open = false; this.value = ""; show(this.el, false); messageView.render(); },
  render() {
    $(".value", this.el).textContent = this.visible ? this.value : "•".repeat(this.value.length);
    const verifying = model.key === "verifying";
    show($(".status .spinner", this.el), verifying);
    $(".status .text", this.el).textContent = verifying ? TEXT.verifying :
      (model.services.length === 0 && model.key === "entered" ? TEXT.loading_services : "");
    $(".error", this.el).textContent = this.error ? CATALOG[this.error].text : "";
  },
  key(ev) {
    const k = ev.key;
    if (k === "Escape") { this.close(); return; }
    if (k === "Tab") { this.visible = !this.visible; this.render(); return; }
    if (k === "Backspace") { this.value = this.value.slice(0, -1); this.error = null; this.render(); return; }
    if (k === "Enter") {
      const key = this.value;
      this.value = "";  // the field and the UI copy are cleared right after sending
      this.error = null;
      this.render();
      api.send("key.set", { key }, (p) => {
        if (!p.success && CATALOG[p.error_code] && CATALOG[p.error_code].where === "dialog") {
          this.error = p.error_code; this.render();
        }
      });
      return;
    }
    if (k.length === 1 && /[A-Za-z0-9]/.test(k)) { this.value += k; this.error = null; this.render(); }
    // all other keys are ignored
  },
};

// ---------------------------------------------------------------- state from the middleware

const api = new ApiClient(onSnapshot, onEvent);

function onSnapshot(s) {
  Object.assign(model, {
    state: s.state, substate: s.substate, reception: s.reception, key: s.key, service: s.service,
    services: s.services, serviceList: s.service_list, languages: s.languages, audioPid: s.audio_pid,
    offset: s.offset_s, volume: s.volume, errorCode: s.error_code, showReconnecting: s.show_reconnecting,
    numberEntry: s.number_entry,
  });
  // The key dialog opens by itself when nothing can play yet (SC-01 step 3).
  if (model.state === "IDLE" && (model.key === "none" || model.key === "invalid") && !keyDialog.open) {
    keyDialog.openDialog();
    if (model.key === "invalid" && model.errorCode === "key_invalid") { keyDialog.error = "key_invalid"; keyDialog.render(); }
  }
  // After a reconnection the first picture may have been missed: a service that
  // already plays with a valid key closes the dialog, as the first picture does.
  if (model.state === "PLAYING" && model.key === "valid" && keyDialog.open) keyDialog.close();
  numberView.render();
  timeshiftView.render();
  messageView.render();
}

function onEvent(type, p) {
  switch (type) {
    case "playback.state-changed": {
      const was = model.substate;
      model.state = p.state; model.substate = p.substate;
      if (p.state !== "PLAYING") { banner.hide(); languageList.close(); }
      if (p.state === "ZAPPING") model.errorCode = null;
      timeshiftView.render(was && was !== "LIVE" && p.substate === "LIVE" ? "live" : undefined);
      break;
    }
    case "service.changed":
      model.service = p; model.errorCode = null;
      if (keyDialog.open) keyDialog.close();  // first picture closes the dialog
      banner.show();  // FR-22
      break;
    case "service.events-changed":
      if (model.service && model.service.service_id === p.service_id) {
        model.service.current_event = p.current_event; model.service.next_event = p.next_event;
      }
      break;
    case "service.list-changed": model.services = p.services; model.serviceList = "available"; break;
    case "service.list-status": model.serviceList = p.status; break;
    case "service.number-entry": model.numberEntry = p.digits; numberView.render(); break;
    case "timeshift.position-changed": model.offset = p.offset_s; timeshiftView.render(); break;
    case "audio.languages-changed": model.languages = p.languages; break;
    case "audio.language-changed": model.audioPid = p.audio_pid; break;
    case "volume.changed": model.volume = { level: p.level, muted: p.muted }; volumeView.render(); break;
    case "key.state-changed":
      model.key = p.state;
      if (p.state === "invalid") {  // SC-02: dialog open with the message
        if (!keyDialog.open) keyDialog.openDialog();
        keyDialog.error = "key_invalid";
      }
      if (keyDialog.open) keyDialog.render();
      break;
    case "reception.state-changed":
      model.reception = p.state; model.showReconnecting = p.show_reconnecting;
      break;
    case "epg.changed":
      if (guide.open) api.send("epg.get", {}, (r) => { if (r.success) { model.epg = r; guide.build(); } });
      break;
    case "error":
      if (p.error_code === "reconnect_failed" && model.state === "PLAYING") {
        notification.show(CATALOG.reconnect_failed.text, 5000, "reconnect_failed");  // while the buffer plays
      } else {
        model.errorCode = p.error_code;
        if (p.error_code === "key_invalid" && !keyDialog.open) { keyDialog.openDialog(); keyDialog.error = "key_invalid"; keyDialog.render(); }
        // A start error after an accepted key closes the dialog, so that the
        // message in the centre is visible; the key is kept (DECISIONS.md D-24).
        if (CATALOG[p.error_code] && CATALOG[p.error_code].where === "center" && keyDialog.open &&
            (model.key === "entered" || model.key === "valid")) keyDialog.close();
      }
      break;
    default: break;
  }
  messageView.render();
}

// ---------------------------------------------------------------- keys

// A key that starts an action ends an error message on screen (FR-62).
function userAction() {
  if (model.errorCode) { model.errorCode = null; messageView.render(); }
}

function command(type, payload) {
  api.send(type, payload, (p) => {
    if (p.success) {
      if (type === "timeshift.rewind" || type === "timeshift.forward") timeshiftView.render("jump");
      if (type === "timeshift.live") timeshiftView.render("live");
      return;
    }
    const entry = CATALOG[p.error_code];
    if (p.error_code === "invalid_state" && type === "key.request" && p.state === "PLAYING") {
      notification.show(TEXT.key_during_playback, 3000, "key_during_playback");
    } else if (entry && entry.where === "center") {
      model.errorCode = p.error_code; messageView.render();
    } else if (entry && entry.where === "dialog") {
      if (!keyDialog.open) keyDialog.openDialog();
      keyDialog.error = p.error_code; keyDialog.render();
    }
  });
}

document.addEventListener("keydown", (ev) => {
  if (ev.ctrlKey) return;  // Ctrl+Q is handled by the Native Shell
  const k = ev.key;
  ev.preventDefault();
  if (keyDialog.open) { keyDialog.key(ev); return; }
  if (guide.open) { guide.key(k); return; }
  if (channelList.open) { channelList.key(k); return; }
  if (languageList.open) { languageList.key(k); return; }

  if (/^[0-9]$/.test(k)) { command("service.digit", { digit: Number(k) }); return; }
  switch (k) {
    case "ArrowRight": userAction(); command("service.next"); break;
    case "ArrowLeft": userAction(); command("service.prev"); break;
    case "ArrowUp": command("volume.up"); break;
    case "ArrowDown": command("volume.down"); break;
    case "m": case "M": command("volume.toggle-mute"); break;
    case "Enter":
      if (model.numberEntry) { userAction(); command("service.number-confirm"); break; }
      userAction();
      channelList.openWith(model.services.map((s) => ({ label: `${s.number}  ${s.name}`, service: s,
        current: model.service && s.service_id === model.service.service_id })),
        model.service ? model.services.findIndex((s) => s.service_id === model.service.service_id) : 0,
        (it) => command("service.select", { service_id: it.service.service_id }));
      break;
    case "g": case "G": userAction(); guide.row = Math.max(0, model.service ? model.services.findIndex((s) => s.service_id === model.service.service_id) : 0); guide.col = undefined; guide.openGuide(); guide.focusNow(); guide.build(); break;
    case "i": case "I": if (model.state === "PLAYING") banner.show(); break;  // FR-25
    case "a": case "A":
      if (model.state !== "PLAYING" || !model.languages.length) break;
      languageList.openWith(model.languages.map((l) => ({ label: languageName(l.language), pid: l.audio_pid,
        current: l.audio_pid === model.audioPid })),
        model.languages.findIndex((l) => l.audio_pid === model.audioPid),
        (it) => command("audio.select", { audio_pid: it.pid }));
      break;
    case "k": case "K":
      userAction();
      api.send("key.request", {}, (p) => {
        if (p.success) keyDialog.openDialog();
        else if (p.error_code === "invalid_state" && p.state === "PLAYING")
          notification.show(TEXT.key_during_playback, 3000, "key_during_playback");
      });
      break;
    case "p": case "P": command("playback.toggle-pause"); break;
    case "r": case "R": command("timeshift.rewind"); break;
    case "f": case "F": command("timeshift.forward"); break;
    case "l": case "L": command("timeshift.live"); break;
    case "Escape": case "Backspace": banner.hide(); break;
    default: break;  // keys without meaning (FR-64)
  }
});
