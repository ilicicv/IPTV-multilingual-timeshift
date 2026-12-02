# 05 Scenarios

Each scenario (SC) is a use case: one user goal or one trigger, described as a complete flow through the modules of `04-architecture.md`, with its alternative and error flows. Routes use d = direct, m = memory (`04-architecture.md`, section 3.4). Message texts are those of the message catalog in `spec/02-requirements.md`.

## Overview

| ID | Scenario | Trigger |
|---|---|---|
| SC-01 | Application start, key entry and first service | User starts the application |
| SC-02 | Wrong key and retry | ECM authentication fails |
| SC-03 | Channel change | Next / previous channel, channel number, channel list, TV guide |
| SC-04 | Channel change during a channel change | New channel change while a service is starting |
| SC-05 | Failures of a service start | A phase of the start fails or times out |
| SC-06 | Pause and resume | P |
| SC-07 | Jump back or forward | R, F |
| SC-08 | Return to live | L, or playback reaches live |
| SC-09 | Audio language change | A and a choice in the language list |
| SC-10 | Volume and mute | Up, Down, M |
| SC-11 | Info banner and TV guide | Service change, I, G |
| SC-12 | Stream interruption and successful reconnect | No stream data for 5 s or two failed keepalives |
| SC-13 | Failed reconnect | Third restore attempt fails |
| SC-14 | Service list and EPG download | Start, midnight, retry timer |
| SC-15 | Service removed from the list during playback | Refreshed service list |
| SC-16 | Loss and recovery of the UI connection | WebSocket connection lost |
| SC-17 | Application shutdown | User closes the application |

---

## SC-01 Application start, key entry and first service

| | |
|---|---|
| Actor, trigger | User starts the application. |
| Preconditions | Configuration file present; headend running. |
| Postconditions | PLAYING / LIVE; recording into the timeshift buffer; key valid for the session. |
| Route | (d) during the start checks, then (d,m) + (m,d). |
| FR | FR-01, FR-02, FR-03, FR-04, FR-05, FR-06, FR-22, FR-23, FR-40, FR-51, FR-68, FR-74, FR-82, FR-83, FR-89, FR-91, FR-92, FR-93, FR-95, FR-99 |

**Main flow**

1. Native Shell starts the DTV Middleware. Configuration loader reads and validates the configuration file and calls `init` of the CA SDK with the Subscriber ID, the salt and the Argon2id parameters.
2. Web API server creates the session token and opens the HTTP server and WebSocket on 127.0.0.1. Native Shell creates the window (video layer below, transparent WebKitGTK view above) and loads the Web UI with the token.
3. Web UI connects, sends `session.auth` and `state.get`; the snapshot shows IDLE and no key, so the Web UI opens the key dialog.
4. In parallel, Service and EPG manager downloads the service list and the EPG on worker threads (SC-14).
5. User types the key in the modal key dialog (masked; Tab shows or hides it; Backspace deletes; other keys are ignored) and presses Enter; Web UI sends `key.set`.
6. CA control checks the form of the key and calls `set_seed` on a worker thread; `completed` is sent; `key.state-changed(entered)`.
7. Zapper starts the first service of the list as in SC-03, steps 4 to 10. When the start reaches the ECM, `key.state-changed(verifying)` is sent and the Web UI shows "Verifying key..."; when `process_ecm` returns `CA_OK`, `key.state-changed(valid)` is sent.
8. On the first picture: PLAYING / LIVE; Web UI closes the dialog and shows the info banner for 5 s. The volume is 20, unmuted; the audio is the first audio stream of the service.

**Alternative and error flows**

| ID | Condition | Flow |
|---|---|---|
| A1 | Configuration file missing or invalid, value outside its allowed range, `init` of the CA SDK rejected, or local HTTP port in use | The error is written to the log and the standard error output; the application does not start. |
| A1b | `set_seed` fails (`CA_ERROR`) | `internal_error`; Web UI shows "An internal error occurred."; dialog stays open, key state unchanged. |
| A2 | Key of invalid form | CA control answers `invalid_key_format` without Argon2id; Web UI shows "Invalid key."; dialog stays open, state unchanged. |
| A3 | Service list not yet received at Enter | The key is kept; Web UI shows "Loading services..."; step 7 starts as soon as a list with at least one service arrives. |
| A4 | Service list unavailable | SC-14, A1. |
| A5 | ECM authentication fails | SC-02. |
| A6 | Another phase of the start fails | SC-05. |

---

## SC-02 Wrong key and retry

| | |
|---|---|
| Actor, trigger | CA SDK: `process_ecm` returns `CA_INVALID_AUTH` during a service start. |
| Preconditions | ZAPPING after a key entry (SC-01, step 7). |
| Postconditions | IDLE with the key dialog open, nothing recorded; or, after the retry, PLAYING / LIVE. |
| Route | (d) only; nothing is recorded. |
| FR | FR-08, FR-09, FR-10, FR-11, FR-64, FR-86, FR-96 |

**Main flow**

1. CA control receives `CA_INVALID_AUTH` and calls `reset` of the CA SDK (keys overwritten with zeros).
2. Zapper stops the start: the DEMUX record channel was never opened; DEMUX live channels closed, IP input closed (`input_close`), RTSP TEARDOWN; ZAPPING → IDLE.
3. `key.state-changed(invalid)`; Web UI shows the key dialog with an empty field and "Invalid key. Please try again." in red.
4. User types the correct key and presses Enter; `key.set` as in SC-01, steps 5 and 6.
5. Zapper starts the same service again with a new RTSP SETUP and PLAY (SC-03, steps 4 to 10).

**Alternative flows**

| ID | Condition | Flow |
|---|---|---|
| A1 | User closes the dialog (Esc) | Receiver stays IDLE, nothing plays; K sends `key.request`, which succeeds in IDLE, and the dialog opens again. |
| A2 | K during ZAPPING | `key.request` → `invalid_state`; no message. |
| A3 | K during PLAYING | `key.request` → `invalid_state`; Web UI shows "Key entry is not available during playback." for 3 s and ignores further K while it is visible; playback, reception and recording continue. |

---

## SC-03 Channel change

| | |
|---|---|
| Actor, trigger | User: Right / Left arrow (`service.next` / `service.prev`), digits with Enter or 2 s pause (`service.digit`, `service.number-confirm`), Enter in the channel list or TV guide (`service.select`). |
| Preconditions | Key entered or verified in the session; PLAYING or IDLE. |
| Postconditions | PLAYING / LIVE on the new service; buffer of the old service deleted. |
| Route | (d) during steps 4 to 7, then (d,m) + (m,d). |
| FR | FR-07, FR-12, FR-13, FR-14, FR-15, FR-17, FR-18, FR-19, FR-20, FR-21, FR-22, FR-44, FR-47, FR-52, FR-72, FR-77, FR-78, FR-79, FR-80, FR-82, FR-85, FR-87, FR-92, FR-100, FR-102, FR-103 |

**Main flow**

1. Web UI sends the command; Web API server answers `accepted`.
2. Zapper determines the target service in the current service list (next or previous with wrap-around, channel number, or `service_id`), identified by its `service_id`.
3. If a service is playing: Media Player `close` (feeding stopped, pipeline destroyed, buffer deleted), DEMUX live channels closed and IP input closed (`input_close`), RTSP TEARDOWN, CA control `clear_cw`. PLAYING → ZAPPING; `playback.state-changed`.
4. RTSP client checks the `rtsp_url`, sends SETUP with `Transport` (client port P) and `X-Subscriber-Id` (3 s), IP input `input_open(P)`, then PLAY (3 s); the IP input feeds the live input of the DEMUX.
5. The IP input reports `first-data` (2 s). Zapper opens the PAT section filter of the DEMUX live input; PSI parser checks the PAT (one program, `program_number` = `service_id`), then the PMT filter is opened and the PMT parsed (video, audio PIDs with languages, CA descriptor) (2 s after the first data).
6. Zapper chooses the audio PID (session preference if offered, otherwise the first audio stream); `audio.languages-changed`.
7. CA control opens the ECM filter on the CA_PID; the first valid ECM (2 s) goes to `process_ecm` → `CA_OK`, control word cached.
8. Zapper calls Media Player `open(service, video PID, audio PIDs, audio PID)`: pipeline created, volume and mute set, video and audio PID selected in the DEMUX playback input (`playback_select`), playing. The DEMUX record channel is opened and connected to `append`; the feeding thread pushes descrambled TS into the DEMUX playback input, which hands the elementary streams to the decoders.
9. Media Player reports `descrambling-check(ok)` (2 s after the key verification).
10. Media Player reports `first-frame`: ZAPPING → PLAYING / LIVE; `service.changed`; `completed` for the command; Web UI shows the info banner for 5 s.

**Alternative and error flows**

| ID | Condition | Flow |
|---|---|---|
| A1 | Channel number unknown | `completed` with success, no change, no message. |
| A2 | Service list empty | The command is ignored. |
| A3 | New channel change during steps 2 to 9 (next, previous, confirmed number, list or guide selection) | SC-04. Typing digits alone does not abort the start. |
| A4 | A phase fails or times out | SC-05. |
| A5 | Started from IDLE | Step 3 is skipped. |

---

## SC-04 Channel change during a channel change

| | |
|---|---|
| Actor, trigger | User requests service B while service A is starting (ZAPPING) or while the stream of A is being restored (RECONNECTING). |
| Preconditions | ZAPPING for A, or PLAYING with RECONNECTING. |
| Postconditions | Start of B in progress; nothing of A remains open. |
| FR | FR-16, FR-59 |

**Main flow**

1. Zapper ends the start (or the restore) of A: the command of A gets `completed` with `aborted`.
2. Everything that A had opened is closed in reverse order: Media Player `close` if opened, DEMUX live channels and IP input, RTSP TEARDOWN (best effort), `clear_cw` if a control word was obtained.
3. Zapper starts B as in SC-03 from step 4.

---

## SC-05 Failures of a service start

| | |
|---|---|
| Actor, trigger | A phase of SC-03 fails or does not finish within its time limit. |
| Preconditions | ZAPPING. |
| Postconditions | IDLE, nothing playing, message on screen; the key is kept (`valid`, or `entered` if the failure came before the ECM; except `key_invalid`). |
| FR | FR-61, FR-62, FR-63, FR-73, FR-78, FR-79, FR-80, FR-84 |

**Failures**

| Phase | Condition | Code | Message |
|---|---|---|---|
| Before SETUP | `rtsp_url` missing or invalid | `service_unavailable` | The service is currently unavailable. |
| SETUP / PLAY | Error status or no response in 3 s | `rtsp_setup_failed` | The service cannot be started. |
| Media Player `open` | The media pipeline cannot be created or fails | `pipeline_error` | The service cannot be started. |
| First data | None within 2 s after PLAY | `no_stream` | The service is currently unavailable. |
| PAT / PMT | Not within 2 s after the first data | `pat_pmt_timeout` | The service is currently unavailable. |
| PAT | More than one program | `unexpected_pat` | Invalid stream content. |
| PAT | `program_number` ≠ `service_id` | `service_mismatch` | Invalid stream content. |
| PMT | No H.264 video, no AAC audio, or no CA descriptor with 0xF123 | `unsupported_stream` | Invalid stream content. |
| ECM | No valid ECM within 2 s after the reception of the PMT; malformed ECMs are discarded and do not restart the 2 s | `ecm_timeout` | The service is currently unavailable. |
| ECM | Authentication fails | `key_invalid` | SC-02 |
| Descrambling check | Check fails or no video start packet within 2 s, e.g. content scrambled with another control word | `descrambling_failed` | The content cannot be descrambled. |

**Common flow**

1. Zapper stops the start and closes everything opened so far in reverse order (Media Player, DEMUX live channels and IP input, RTSP TEARDOWN, `clear_cw`); ZAPPING → IDLE.
2. The command that started the service gets `completed` with `success: false` and the code; the specific cause is written to the log.
3. Web UI shows the message of the code until the user presses a key that starts an action.
4. The user retries by selecting the service again (SC-03).

A media pipeline failure during playback (`pipeline_error`) is handled the same way: playback stops, PLAYING → IDLE, message until the next user action.

---

## SC-06 Pause and resume

| | |
|---|---|
| Actor, trigger | User presses P (`playback.toggle-pause`). |
| Preconditions | PLAYING / LIVE or TIMESHIFT (pause); PLAYING / PAUSED (resume). |
| Postconditions | PAUSED, or TIMESHIFT after resume. |
| Route | Paused: (d,m). After resume: (d,m) + (m,d). |
| FR | FR-26, FR-27, FR-28, FR-29, FR-37, FR-64 |

**Main flow (pause)**

1. Zapper allows the command and calls Media Player `pause`.
2. Media Player pauses the pipeline; feeding stops because no data is requested; reception and `append` continue.
3. `done(pause)` → `state-changed(PAUSED)`, `position(offset)` → `playback.state-changed`, `timeshift.position-changed`; `completed`.
4. Web UI shows the offset -mm:ss; Media Player sends `position` every 1 s while paused.

**Main flow (resume)**

1. P again: Zapper calls Media Player `resume`; the pipeline plays from the paused position.
2. `state-changed(TIMESHIFT)`, `position`; `completed`.

**Alternative flows**

| ID | Condition | Flow |
|---|---|---|
| A1 | Paused position overwritten (paused longer than 30 minutes) | Media Player moves the position to the oldest random access point, stays PAUSED, sends `position`; no message. |
| A2 | P in IDLE or ZAPPING | `invalid_state`; no message. |

---

## SC-07 Jump back or forward

| | |
|---|---|
| Actor, trigger | User presses R or F one or more times (`timeshift.rewind`, `timeshift.forward`). |
| Preconditions | PLAYING. |
| Postconditions | TIMESHIFT, PAUSED (if paused before) or LIVE (if the jump reaches live). |
| Route | (d,m) + (m,d). |
| FR | FR-30, FR-31, FR-32, FR-33, FR-34, FR-35, FR-36, FR-37, FR-39, FR-64, FR-97 |

**Main flow**

1. Every press: Web UI sends one command; Web API server answers `accepted`.
2. Zapper adds 10 s per press (R negative, F positive) and restarts the 400 ms debounce interval with every press.
3. When the interval expires: Zapper calls Media Player `seek(total offset)` once.
4. Media Player computes the target, finds the last random access point at or before it, flushes the DEMUX playback input and the pipeline once and restarts feeding there.
5. `state-changed` (from LIVE to TIMESHIFT), `position(offset)`, `done(seek)`; `completed` for all commands of the group.
6. Web UI shows the offset for 5 s.

**Alternative flows**

| ID | Condition | Flow |
|---|---|---|
| A1 | F while LIVE (total offset ≥ 0) | No seek; `completed`; nothing changes. |
| A2 | Target before the oldest kept moment | Jump to the oldest random access point. |
| A3 | Target reaches live | As `go_live`: LIVE, "LIVE" shown (also when paused: playback starts). |
| A4 | Paused | The paused position moves and the picture at the new position is shown; stays PAUSED (unless A3). |
| A5 | R or F in IDLE or ZAPPING | `invalid_state`; no message. |
| A6 | F at live followed by R within 400 ms | The running total is clamped at every press: F at live adds 0, so the result is a jump of -10 s. |

---

## SC-08 Return to live

| | |
|---|---|
| Actor, trigger | User presses L (`timeshift.live`), or playback behind live reaches the end of the received content. |
| Preconditions | PLAYING / PAUSED or TIMESHIFT. |
| Postconditions | PLAYING / LIVE. |
| FR | FR-38, FR-39 |

**Main flow**

1. Zapper calls Media Player `go_live`.
2. Media Player sets the position to the last random access point before the end of the buffer, flushes, plays.
3. `state-changed(LIVE)`, `done(go_live)`; `completed`; Web UI shows "LIVE".

**Alternative flow**

| ID | Condition | Flow |
|---|---|---|
| A1 | Playback reaches the end of the received content while reception is running | Media Player switches to LIVE by itself and sends `state-changed(LIVE)`. |

---

## SC-09 Audio language change

| | |
|---|---|
| Actor, trigger | User presses A, chooses a language and presses Enter (`audio.select`). |
| Preconditions | PLAYING (any substate). |
| Postconditions | Selected audio plays; the language is the session preference. |
| FR | FR-49, FR-50, FR-51, FR-52, FR-98 |

**Main flow**

1. Web UI shows the language list from its model (`audio.languages-changed`; untagged audio shown as "Unknown").
2. Enter: `audio.select(audio_pid)`; Zapper checks the PID and stores the language as the session preference.
3. Zapper calls Media Player `select_audio`; the DEMUX switches its audio PID channel (`select_audio`, `playback_flush(audio)`) and the media pipeline flushes only the audio branch; the video continues; the buffer is unchanged.
4. `flush-done(audio)` → `done(select_audio)` → `audio.language-changed`; `completed`.

**Alternative flow**

| ID | Condition | Flow |
|---|---|---|
| A1 | Next service | SC-03, step 6 uses the preference, or the first audio stream if the service does not offer it; the preference is kept. |
| A2 | "Unknown" (untagged audio) chosen | The audio of the current service changes; the session preference is not changed. |

---

## SC-10 Volume and mute

| | |
|---|---|
| Actor, trigger | User presses Up, Down or M (`volume.up`, `volume.down`, `volume.toggle-mute`), also with key repeat. |
| Preconditions | Application running. |
| Postconditions | New volume or mute state, kept for the session. |
| FR | FR-40, FR-41, FR-42, FR-43, FR-44 |

**Main flow**

1. Every press: one command. Zapper calls Media Player `set_volume(level ± 5, within 0 to 100)` or `set_mute`.
2. Media Player stores the value and applies it to the pipeline (`level / 100`).
3. `volume.changed`; `completed`.

**Alternative flows**

| ID | Condition | Flow |
|---|---|---|
| A1 | Up or Down while muted | Unmute and change by 5 from the level before muting. |
| A2 | Unmute with M | The level before muting is restored. |
| A3 | New pipeline after a channel change | Media Player applies the stored level and mute state after `create`. |

---

## SC-11 Info banner and TV guide

| | |
|---|---|
| Actor, trigger | Service change (banner), I (banner), G (guide). |
| Preconditions | Application running. |
| Postconditions | Panel shown or closed. |
| FR | FR-22, FR-23, FR-24, FR-25, FR-45, FR-46, FR-47, FR-48, FR-65, FR-66, FR-67, FR-76 |

**Main flow (info banner)**

1. On `service.changed` (or I, handled by the Web UI alone), the Web UI shows number, name, current and next event from its model, which `service.events-changed` keeps up to date; the events are those current at the moment the banner is shown; a missing event leaves its field empty.
2. After 5 s the Web UI hides the banner.

**Main flow (TV guide)**

1. G: Web UI sends `epg.get`; `completed` carries the EPG of the current day.
2. Web UI shows the guide as an opaque panel: one row per service, events on a time axis in local time, current events highlighted.
3. Arrows move inside the guide (Web UI only); the details of the selected event are shown.
4. Enter on an event: `service.select` (SC-03). Esc or Backspace closes the guide.

**Alternative flows**

| ID | Condition | Flow |
|---|---|---|
| A1 | No EPG data | The guide shows "EPG data is currently unavailable."; all other functions work. |
| A2 | New EPG data while the guide is open | `epg.changed`; the Web UI requests and shows the new data. |

---

## SC-12 Stream interruption and successful reconnect

| | |
|---|---|
| Actor, trigger | No `stream-activity` for 5 s, or two consecutive failed keepalive requests. |
| Preconditions | PLAYING / RECEIVING. |
| Postconditions | RECEIVING again; same substate as before; buffer kept. |
| Route | During the interruption (m,d); after the restore (d,m) + (m,d). |
| FR | FR-53, FR-54, FR-55, FR-56, FR-57, FR-60, FR-81, FR-101 |

**Main flow**

1. RTSP client: RECEIVING → RECONNECTING; `reception.state-changed`.
2. Media Player keeps playing buffered content if paused or behind live. When it is live or reaches the end of the received content, it sends `end-of-buffer` and waits there for new data (substate LIVE, the last picture stays on screen); the Web UI shows "Reconnecting..." with a loading indicator.
3. Restore attempt n (n = 1, 2, 3): TEARDOWN (best effort), wait 1 s, 2 s or 4 s, SETUP and PLAY, first data, PAT and PMT with the same PIDs as at the start, ECM with the same control word (`process_ecm` → `CA_OK`).
4. On success: Zapper calls Media Player `mark_reconnect` and reception continues into the same buffer; RECONNECTING → RECEIVING; the message disappears; no info banner.
5. When playback crosses the reconnect marker, the Media Player flushes the DEMUX playback input and the pipeline once.

**Alternative flows**

| ID | Condition | Flow |
|---|---|---|
| A1 | Single RTP packets lost (no interruption) | Loss marker; data passed with DISCONT; no flush, no restore, no message. |
| A2 | PMT PIDs differ, or the ECM gives another control word (`CA_CW_CHANGED`), after the restore | The attempt counts as failed. |
| A3 | Channel change during the restore | SC-04. |
| A4 | All attempts fail | SC-13. |

---

## SC-13 Failed reconnect

| | |
|---|---|
| Actor, trigger | The third restore attempt fails. |
| Preconditions | PLAYING / RECONNECTING. |
| Postconditions | Reception STOPPED; IDLE when no buffered content is left. |
| FR | FR-58 |

**Main flow**

1. RTSP client stops restoring: RECONNECTING → STOPPED; `reception.state-changed(STOPPED)`, `error(reconnect_failed)`.
2. While buffered content still plays (m,d), the Web UI shows "Failed to reconnect. Please try again later." as a 5 s notification.
3. When playback reaches the end of the buffered content (at once if live): Zapper closes the Media Player, DEMUX live channels and IP input, `clear_cw`; PLAYING → IDLE; the Web UI shows the message until the next user action.
4. The user retries by selecting a service (SC-03).

**Alternative flow**

| ID | Condition | Flow |
|---|---|---|
| A1 | Playback paused | The user may stay paused; the buffer is not overwritten because no new data arrives; after resume, step 3 follows at the end of the buffer. |

---

## SC-14 Service list and EPG download

| | |
|---|---|
| Actor, trigger | Application start; midnight local time; retry timer. |
| Preconditions | Application running. |
| Postconditions | Valid service list and EPG, or the previous data kept. |
| FR | FR-06, FR-68, FR-69, FR-70, FR-72, FR-74, FR-75, FR-76 |

**Main flow**

1. Service and EPG manager sends `GET /services`, `GET /epg?date=<today>` and `GET /epg?date=<tomorrow>` (local dates) on worker threads.
2. On success the new data replaces the old: `service.list-changed`, `epg.changed`; times converted to local time; invalid entries ignored and logged.
3. At midnight the same requests run again, the EPG with the new date.

**Alternative flows**

| ID | Condition | Flow |
|---|---|---|
| A1 | Service list download fails or returns an empty list | Previous list kept (none at the first start: "The service list is currently unavailable."); retry after 1 minute, then every 5 minutes. When a list with at least one service arrives and a key has been entered, the first service starts (SC-03). |
| A2 | EPG download fails | Previous EPG kept; no message; retry after 1 minute, then every 5 minutes. |
| A3 | Playing service missing from the new list | SC-15. |

---

## SC-15 Service removed from the list during playback

| | |
|---|---|
| Actor, trigger | A refreshed service list does not contain the playing service. |
| Preconditions | PLAYING. |
| Postconditions | IDLE; new service list valid. |
| FR | FR-71, FR-72 |

**Main flow**

1. Service and EPG manager reports the new list; `service.list-changed`.
2. Zapper closes the Media Player, DEMUX live channels and IP input, sends TEARDOWN and calls `clear_cw`; PLAYING → IDLE.
3. `error(service_unavailable)`; Web UI shows an empty screen with "The service is currently unavailable.".
4. Channel navigation uses only the new list; a new service at the channel number of the removed one is a different service (its own `service_id`).

---

## SC-16 Loss and recovery of the UI connection

| | |
|---|---|
| Actor, trigger | The WebSocket connection is lost (internal failure of the web content process). |
| Preconditions | Application running. |
| Postconditions | UI connected again and showing the current state. |
| FR | FR-87, FR-88, FR-89, FR-90 |

**Main flow**

1. DTV Middleware notices the closed connection; playback, reception and recording continue.
2. If the web content process has terminated, the Native Shell receives `web-process-terminated` and reloads the Web UI with the same session token.
3. Web UI reconnects every 1 s with the same token: `session.auth`, then `state.get`.
4. DTV Middleware takes the snapshot and enables events for the connection in one step; the Web UI redraws from the snapshot, including an error message still on screen, "Reconnecting..." and a channel number being typed.
5. Commands whose `completed` did not arrive before the loss are considered lost.

**Alternative flow**

| ID | Condition | Flow |
|---|---|---|
| A1 | A second authorised connection | It replaces the first one. |
| A2 | Wrong token or Origin | `unauthorized`; the connection is closed. |

---

## SC-17 Application shutdown

| | |
|---|---|
| Actor, trigger | User presses Ctrl+Q (the only exit key); or the window manager requests to close the window (Alt+F4, end of session), which the Native Shell handles the same way. |
| Preconditions | Application running, any state. |
| Postconditions | Process ended; no buffer, no keys in memory. |
| FR | FR-85, FR-86, FR-94, FR-100 |

**Main flow**

1. Native Shell catches Ctrl+Q (GTK accelerator, before the page) or the close request of the window and asks the DTV Middleware to stop; the Web UI is not involved.
2. Media Player `close` (feeding stopped, pipeline destroyed, buffer deleted); DEMUX live channels and IP input closed.
3. RTSP TEARDOWN if a session is active (1 s, best effort).
4. CA control calls `reset` of the CA SDK (user key and control word overwritten with zeros).
5. WebSocket and HTTP server closed; the application exits.
