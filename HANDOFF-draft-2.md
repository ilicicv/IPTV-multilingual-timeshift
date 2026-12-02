# HANDOFF (working draft 2)

> Working version 2. It replaces `HANDOFF-draft.md` (draft 1) and becomes `HANDOFF.md` after the final review.

## 0. What changed since draft 1

Main changes in the documents since draft 1 (the content of draft 1 is otherwise kept):

| # | Area | Change | Where |
|---|---|---|---|
| 1 | Control word and threads | The control word is shared between the control thread and the feeding thread without a lock, only by ordering: written only before `open` of the Media Player, only compared during a restore, erased only after `close` has returned. Every path that erases it is listed. | `04-architecture.md` §4 rule 3, `api/ca-sdk-api.md` |
| 2 | `reset` and `clear_cw` | `reset` erases the user key and the control word (`key_invalid`, exit); `clear_cw` erases only the control word (all other paths). `reset` keeps the `init` values; `set_seed` may be called again after it. | ARCH-08, `api/ca-sdk-api.md` |
| 3 | `init` of the CA SDK | Called once at start by the Configuration loader, not by CA control. | `api/ca-sdk-api.md`, ARCH-09, SQ-01 |
| 4 | ECM time limit | `ecm_timeout` 2 s is counted from the reception of the PMT and is not restarted by discarded (malformed) ECM sections. | TR-17, SC-05, ST-02 |
| 5 | Descrambling check | Its reliability is stated (clear TS header, false 00 00 01 with about 2^-24); the log record `CHECK` names the cause (`check_failed`, `no_video_start`). | TR-23, `api/log-format.md` |
| 6 | Service list status | `loading` only while the first download is in progress; `unavailable` after a failed or empty download while no list exists; `available` as soon as a valid list exists. | FR-06, `api/ws-api.md` |
| 7 | End of buffer during an interruption | The Media Player sends `end-of-buffer` and waits in LIVE with the last picture; STOPPED is a reception state inside PLAYING; at the end of the buffered content the receiver goes to IDLE. | `api/player-api.md`, SC-12, SC-13, ST-01b |
| 8 | PMT changes | Stated as an MVP limitation: the PMT is taken once at the start; later changes are logged and ignored. | `00-overview.md` §7 |
| 9 | State diagrams | ST-01 is split into three small diagrams (ST-01 main states, ST-01a substates of PLAYING, ST-01b reception state); the transition table is the complete description. Ctrl+Q is the exit (a window close request is handled the same way). | `06-sequences.md` §1 |
| 10 | Order in `06-sequences.md` | State diagrams first (§1), sequence diagrams second (§2); title "06 State diagrams and sequences". | `06-sequences.md` |
| 11 | Sequences | CA control is a participant wherever the Zapper uses the CA SDK (SQ-02, SQ-07); SQ-03 shows the exact `process_ecm` result codes. | `06-sequences.md` §2 |
| 12 | Data path | Table of the standard and data type of every numbered step (RTP/UDP, MPEG-TS, CISSA-style, PES, YUV/PCM). | `04-architecture.md` §3.1 |
| 13 | Module interactions | Layered down to Drivers / HAL (NIC, GPU, audio, keyboard); the headend is reached only through the NIC; rendering is a dashed arrow; Zapper → CA control and Configuration loader → CA SDK (`init`) added. | `04-architecture.md` §1.2 |
| 14 | Tests | T-78 adds the run with only malformed ECM sections; T-80 adds the PMT without CA descriptor; T-94 is explained as the keyboard test under HLR-15. | `07-test-spec.md` |
| 15 | Decision log | Deleted and merged decisions are removed; no old full-CAS model (EMM, service key, CW rotation, key parity) and no AWAITING_KEY or `emm_timeout` remain; 337 decisions. | `spec/decisions.md` |
| 16 | Submission PDF | The log format (ARCH-28) is part of Appendix A, because the tests check its records. | PDF |
| 17 | Atomic FRs | Eight FRs that joined two behaviours are split; the second behaviour is a new FR with the next free number under the same HLR: FR-95 (Tab shows the key), FR-96 (K reopens the dialog), FR-97 (offset after a jump), FR-98 (untagged audio), FR-99 (keys in the key dialog), FR-100 (closing the RTSP session), FR-101 (buffer kept on restore), FR-102 (CW erased on a service change); Ctrl+Q removed from FR-66 (it is FR-94). Tests T-95 to T-102 added; the demonstration is now T-DEMO; 102 FRs. | `02-requirements.md`, `07-test-spec.md`, `03-traceability.md`, `05-scenarios.md` |
| 18 | Non-functional requirements | Overview table mapping the non-functional categories (performance, time limits, security, reliability, resources, platform, portability, usability, configurability, error handling) to the existing TRs, HLRs and FRs. | `02-requirements.md` §3.8 |
| 19 | Verification plan | Methods, how TRs and inspections are verified, order, regression, entry and exit criteria. | `07-test-spec.md` §0 |
| 20 | Channel change time | New FR-103: first picture of the new service within 3 s of the key press under normal conditions; test T-103 measures it from the log (`CMD` to `FIRST_FRAME`). | `02-requirements.md` §2.25, `07-test-spec.md` |


## 1. What this repository is

Specification and design of **SDTV1 · M12 Broadband Managed IPTV receiver: multilingual protected timeshift**, variant **Linux + Web**. It contains no code. It is written so that a developer or an AI can implement the receiver and the simulated headend from it without this conversation.

In one paragraph: a Linux receiver requests a scrambled MPEG-TS service over RTSP and receives it as RTP. It parses PAT and PMT itself, obtains the control word from an ECM with a key derived from the user's seed (ECM-lite), records the still-scrambled stream into a 30-minute RAM timeshift buffer, and plays it through GStreamer, descrambling only on read. A web UI in WebKitGTK, drawn over the native video in one window, controls everything over a local WebSocket. The service list and the EPG come from an OTT middleware REST server.

## 2. Reading order

| # | Document | Read it for |
|---|---|---|
| 1 | `spec/00-overview.md` | Scope, system boundary, MVP and extensions, layer mapping, glossary |
| 2 | `spec/01-user-stories.md` | User goals (US-xx) |
| 3 | `spec/02-requirements.md` | HLR, FR and TR; message catalog; key map |
| 4 | `design/04-architecture.md` | Modules (ARCH-xx), signal paths, threads, states, errors and time limits |
| 5 | `design/api/*.md` | Exact APIs and interfaces: operations, events, messages, byte layouts |
| 6 | `design/05-scenarios.md` | Complete flows (SC-xx) with error flows |
| 7 | `design/06-sequences.md` | State diagrams and transition table (ST-xx), sequence diagrams (SQ-xx) |
| 8 | `design/07-test-spec.md` | Tests (T-xx), test environment |
| 9 | `spec/03-traceability.md` | US > HLR > FR > TR > ARCH > SC > T |

`spec/decisions.md` is the working log of how the design was decided. It is history only; no other document depends on it.

## 3. Conventions

| Item | Rule |
|---|---|
| IDs | `US-xx`, `HLR-xx`, `FR-xx`, `TR-xx`, `ARCH-xx`, `SC-xx`, `SQ-xx`, `ST-xx`, `T-xx`; two digits, stable. |
| Tests | `T-xx` verifies `FR-xx` (same number); `T-DEMO` is the demonstration with and without the correct key. |
| Requirements | Atomic, self-contained, "shall"; Parent column = previous level only. |
| Language | All documents and all user-facing texts are in English. |
| Diagrams | Mermaid; module names as in `04-architecture.md`. |

## 4. What to build

| Component | Layer | Build or use | Specified in |
|---|---|---|---|
| Web UI (Model-View-Presenter) | Applications | build | ARCH-01, `api/ws-api.md` |
| Native Shell (GTK window, WebKitGTK, token hand-over) | Middleware / AL | build | ARCH-02 |
| DTV Middleware: Web API server, service and EPG manager, zapper and state machine, RTSP client, PSI parser, CA control, configuration loader | Middleware / AL | build | ARCH-03 to ARCH-09 |
| Media Player (custom) with timeshift buffer and index | Middleware / AL | build | ARCH-10, ARCH-11, `api/player-api.md` |
| DTV SDK: IP input, media pipeline adapter, CA interface | Platform / PAL | build | ARCH-12, ARCH-14, `api/dtv-sdk-api.md`, `api/media-pipeline-api.md` |
| Software DEMUX (live input: record channel, section filters; playback input: video and audio PID channels, PES, PTS/DTS) | Platform / PAL | build | ARCH-13, `api/demux-api.md` |
| CA SDK (software, ECM-lite, CISSA-style) | Platform / PAL | build | ARCH-15, `api/ca-sdk-api.md` |
| GTK, WebKitGTK, GStreamer, OpenSSL 3.2+ (or OpenSSL with libargon2), libsoup 3, json-glib | Platform / PAL | use | TR-42, section 7 |
| Simulated headend (REST, RTSP, RTP, ECM, scrambling, test scenarios) in Python 3 (asyncio) | outside the receiver | build | `api/headend-interface.md` |
| Test media | outside the receiver | prepare with FFmpeg, check with ffprobe | `07-test-spec.md`, section 1 |

## 5. Rules that are easy to get wrong

1. The timeshift buffer holds the stream **scrambled, as received**; descrambling happens only on read, in the feeding thread. Keys are never written to files, logs or the buffer.
2. Live TV also goes through the buffer: there is no direct route to the decoders.
3. Recording starts only after the key has been verified on the ECM.
4. The DTV Middleware decides whether a command is allowed; the Web UI holds no command logic, but it does keep presentation timers.
5. One control thread with one message queue changes all state; the buffer is the only structure shared between threads (one mutex, short critical sections).
6. `close` of the Media Player returns only after the feeding thread has stopped; `clear_cw` comes after it.
7. Every jump starts at a random access point (`random_access_indicator`); the time axis of the buffer is the arrival time, not the PCR.
8. `service_id` from REST must equal `program_number` in the PAT.
9. Section filters deliver only CRC-checked single sections; the ECM format is known only to the CA SDK.
10. The receiver sends codes, the Web UI chooses the text from the message catalog.
11. The key never appears in any log (`key.set` is logged as `"key": "***"`), and the Web UI clears its copy right after sending it.
12. The EPG is downloaded for the current and the next day; the guide shows the current day.
13. The receiver writes the mandatory log records of `design/api/log-format.md`; most tests are evaluated from them.
14. There is one software DEMUX (separate component): its live input fills the buffer and the section parsers, its playback input feeds the decoders with elementary streams; GStreamer never demultiplexes.
15. `clear_cw` and `reset` are called only after `close` of the Media Player has returned; `reset` only at `key_invalid` and at exit, `clear_cw` on every other path.
16. `ecm_timeout` runs 2 s from the PMT and is not restarted by discarded ECM sections.
17. RECEIVING, RECONNECTING and STOPPED are reception states inside PLAYING, not main states.
18. `init` of the CA SDK is called once, at start, by the Configuration loader.

## 6. MVP and extensions

The MVP is listed in `spec/00-overview.md`, section 3.1. Extensions that must not be built now: disk buffer, extended info banner, subtitles, encryption of the clear payload remainder, CW rotation and full CAS key hierarchy, multi-day EPG, permanent offset display, dynamic PMT changes, persistence of preferences.

## 7. Implementation technology

| # | Item | Decision |
|---|---|---|
| 1 | Native part | C++17, CMake, CTest; control thread as a GLib main loop. |
| 2 | Libraries | OpenSSL 3.2+ (AES-128-CBC, AES-128-GCM, Argon2id; older OpenSSL with libargon2); libsoup 3 with json-glib; own RTSP client (GIO), no `rtspsrc`. |
| 3 | Simulated headend | Python 3 (asyncio), e.g. aiohttp, `cryptography`, `argon2-cffi`; independent of the receiver code. |
| 4 | Test hook to dump the buffer (T-83) | Test build only: configuration field `test.buffer_dump_path` (`design/api/config-file.md`); the WebSocket API is unchanged. |
| 5 | Test values (tolerances, seeds, tones, test services) | Confirmed, as in `07-test-spec.md`. |
| 6 | Default values (REST timeout 10 s, port 8080, section queue 16, stream activity 500 ms, config path) | Confirmed, as in `design/api/`. The R/F debounce is a constant of 400 ms. |

## 8. How to know it works

Run the tests of `design/07-test-spec.md` against the simulated headend; record Passed, Failed, Not executed or Not verifiable with evidence. Build and successful start are not proof of function. The demonstration for the defence is T-DEMO.

## 9. Feasibility checks (spikes)

Throwaway scripts were run on the development machine (Ubuntu with X11, GStreamer 1.24.2, OpenSSL 3.0.13, WebKitGTK 4.1 and 6.0); they are not project code.

| Check | Result |
|---|---|
| Transparent WebKitGTK view over GStreamer video in one GTK3 window (`Gtk.Overlay`, `gtksink`, transparent `WebKit2.WebView`) | Works: the video is visible through the semi-transparent banner. |
| Two application sources (H.264 and AAC elementary streams) fed from one thread, queues limited by time; pause; flush while paused with preroll; resume | Works: about 30 frames/s, no frame while paused, the new picture is shown after the flush, playback continues. It works only with **one common timestamp base** for video and audio (now specified in the DEMUX API). |
| Descrambling speed (AES-128-CBC on 184-byte payloads, `openssl speed`) | About 1.35 GB/s on one thread against 1.25 MB/s needed for 10 Mbit/s. |
| Packages | Missing on the test machine and needed: `gstreamer1.0-plugins-bad` (`h264parse`), `libargon2-dev` (OpenSSL 3.0 has no Argon2id), `ffmpeg` (test media). `gtk4paintablesink` is missing, so GTK 3 with `gtksink` and WebKit2 4.1 is used. |
