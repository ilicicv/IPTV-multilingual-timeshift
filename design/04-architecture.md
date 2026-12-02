# 04 Architecture

## 1. Overview

### 1.1 Layered block diagram

The receiver follows the host software stack. The `ARCH-xx` IDs of the blocks are given in section 2.

```mermaid
flowchart TB
    subgraph APP ["<span style='font-size:22px'><b>Applications</b></span>"]
        direction LR
        UI["<div style='width:1160px;height:85px;display:flex;flex-direction:column;justify-content:center;text-align:center'><div><b style='font-size:18px'>Web UI</b><br/>Live TV App, Model-View-Presenter<br/>Models, Views, Presenters<br/>WebSocket client</div></div>"]
    end
    subgraph AL ["<span style='font-size:22px'><b>Middleware / AL</b></span>"]
        direction LR
        RT["<div style='width:260px;height:255px;display:flex;flex-direction:column;justify-content:center;text-align:center'><div><b style='font-size:18px'>Application runtime</b><br/>Native Shell<br/>WebKitGTK</div></div>"]
        DTV["<div style='width:260px;height:255px;display:flex;flex-direction:column;justify-content:center;text-align:center'><div><b style='font-size:18px'>DTV Middleware</b><br/>Web API server<br/>Service and EPG manager<br/>Zapper and state machine<br/>RTSP client and reconnect<br/>PSI parser<br/>CA control<br/>Configuration loader</div></div>"]
        MP["<div style='width:260px;height:255px;display:flex;flex-direction:column;justify-content:center;text-align:center'><div><b style='font-size:18px'>Media Player</b><br/>(custom)<br/>Timeshift buffer and index</div></div>"]
        UIF["<div style='width:260px;height:255px;display:flex;flex-direction:column;justify-content:center;text-align:center'><div><b style='font-size:18px'>UI frameworks</b><br/>GTK</div></div>"]
        RT ~~~ DTV ~~~ MP ~~~ UIF
    end
    subgraph PAL ["<span style='font-size:22px'><b>Platform / PAL / OS</b></span>"]
        direction LR
        OS["<div style='width:153px;height:165px;display:flex;flex-direction:column;justify-content:center;text-align:center'><div><b style='font-size:18px'>OS in the small</b><br/>Linux kernel<br/>threads, sockets</div></div>"]
        LIB["<div style='width:153px;height:165px;display:flex;flex-direction:column;justify-content:center;text-align:center'><div><b style='font-size:18px'>Common libraries</b><br/>GTK, GLib<br/>HTTP / WebSocket<br/>crypto</div></div>"]
        SDK["<div style='width:153px;height:165px;display:flex;flex-direction:column;justify-content:center;text-align:center'><div><b style='font-size:18px'>DTV SDK</b><br/>IP input<br/>Media pipeline adapter<br/>CA interface</div></div>"]
        AV["<div style='width:153px;height:165px;display:flex;flex-direction:column;justify-content:center;text-align:center'><div><b style='font-size:18px'>A/V SDK</b><br/>GStreamer<br/>SW video decoder<br/>SW audio decoder<br/>volume, output</div></div>"]
        CA["<div style='width:153px;height:165px;display:flex;flex-direction:column;justify-content:center;text-align:center'><div><b style='font-size:18px'>CA SDK</b><br/>ECM-lite<br/>CISSA-style descrambling</div></div>"]
        DMX["<div style='width:153px;height:165px;display:flex;flex-direction:column;justify-content:center;text-align:center'><div><b style='font-size:18px'>Software DEMUX</b><br/>live input: record channel, section filters<br/>playback input: video and audio PID channels</div></div>"]
        OS ~~~ LIB ~~~ SDK ~~~ AV ~~~ CA ~~~ DMX
    end
    subgraph HAL ["<span style='font-size:22px'><b>Drivers / HAL</b></span>"]
        direction LR
        GPU["<div style='width:386px;height:55px;display:flex;flex-direction:column;justify-content:center;text-align:center'><div><b style='font-size:18px'>GPU</b></div></div>"]
        HMI["<div style='width:386px;height:55px;display:flex;flex-direction:column;justify-content:center;text-align:center'><div><b style='font-size:18px'>HMI</b><br/>keyboard</div></div>"]
        IO["<div style='width:386px;height:55px;display:flex;flex-direction:column;justify-content:center;text-align:center'><div><b style='font-size:18px'>I/O</b><br/>NIC, audio</div></div>"]
        GPU ~~~ HMI ~~~ IO
    end
    APP ~~~ AL
    AL ~~~ PAL
    PAL ~~~ HAL
    class UI app
    class RT,DTV,MP,UIF al
    class OS,LIB,SDK,AV,CA,DMX pal
    class GPU,HMI,IO hal
    classDef app fill:#d6e4ff,stroke:#2f5fb3,color:#0b1f44
    classDef al fill:#d9f2e3,stroke:#2e8b57,color:#0d2b1a
    classDef pal fill:#fff1cc,stroke:#c08a00,color:#3a2a00
    classDef hal fill:#f3dcdc,stroke:#a33b3b,color:#3a0f0f
    classDef ext fill:#eeeeee,stroke:#777777,color:#222222
    style APP fill:#f2f6ff,stroke:#2f5fb3,color:#111111,font-weight:bold
    style AL fill:#f2fbf6,stroke:#2e8b57,color:#111111,font-weight:bold
    style PAL fill:#fffaf0,stroke:#c08a00,color:#111111,font-weight:bold
    style HAL fill:#fdf3f3,stroke:#a33b3b,color:#111111,font-weight:bold
```

The receiver has no tuner, no hardware demultiplexer and no hardware descrambler: the network interface replaces the front-end, demultiplexing is done by one software DEMUX in Platform / PAL / OS (with a live input and a playback input), and descrambling by the software CA SDK. No hardware video or audio decoder is used: H.264 and AAC are decoded by the SW video and SW audio decoders of GStreamer (A/V SDK), so the generic DEMUX, CAS, VDEC and ADEC blocks of Drivers / HAL are replaced by software blocks in Platform / PAL / OS.

### 1.2 Module interactions

The layers are drawn from top to bottom as in 1.1; every module carries the name of its block (DTV MW = DTV Middleware, Runtime = application runtime). A solid arrow is a call or request to the module below; a double arrow is a call with results and events back to the caller; a dashed line marked ▲ is an event, a callback or rendered output that goes up to the module above. The headend is reached only through the network interface in Drivers / HAL; the keyboard events reach the Native Shell window, which passes them to the Web UI and handles Ctrl+Q itself.

```mermaid
flowchart TB
    subgraph APPL ["Applications"]
        UI["Web UI"]
    end
    subgraph AL ["Middleware / AL"]
        SH["Runtime: Native Shell + WebKitGTK"]
        API["DTV MW: Web API server"]
        CFG["DTV MW: Configuration loader"]
        ZAP["DTV MW: Zapper and state machine"]
        SEM["DTV MW: Service and EPG manager"]
        RTSP["DTV MW: RTSP client and reconnect"]
        PSI["DTV MW: PSI parser"]
        CAC["DTV MW: CA control"]
        TP["Media Player (custom)"]
        BUF[("Timeshift buffer and index")]
    end
    subgraph PALL ["Platform / PAL / OS"]
        IN["DTV SDK: IP input"]
        DMX["Software DEMUX"]
        CA["CA SDK"]
        MPA["DTV SDK: Media pipeline adapter"]
        GST["A/V SDK: GStreamer SW decoders"]
    end
    subgraph HALL ["Drivers / HAL"]
        KBD["Keyboard (HMI)"]
        GPU["GPU"]
        AUD["Audio output"]
        NIC["NIC"]
    end
    subgraph EXT ["External (headend, simulated)"]
        REST["OTT MW REST server"]
        HE["Streaming server"]
    end

    UI <-- "commands / events (WebSocket)" --> API
    UI -. "loaded by the Shell, token ▲" .- SH
    SH -. "key events ▲" .- KBD
    SH -. "video layer ▲ (render)" .- GST
    API <--> ZAP
    CFG --> ZAP
    ZAP --> SEM
    ZAP --> RTSP
    ZAP <-- "set_seed, clear_cw, reset" --> CAC
    ZAP -. "PAT, PMT ▲" .- PSI
    ZAP <-- "open, pause, seek, ..." --> TP
    ZAP -- "open input" --> IN
    ZAP -- "live PID channels, section filters" --> DMX
    CFG -- "init" --> CA
    CAC --> CA
    PSI -. "sections ▲" .- DMX
    CAC -. "ECM ▲" .- DMX
    TP -. "append ▲ (packet group)" .- DMX
    TP --> BUF
    TP -- "descramble" --> CA
    TP -- "playback input" --> DMX
    TP <-- "create, play, pause, flush" --> MPA
    IN -- "live input" --> DMX
    DMX -- "video and audio ES" --> MPA
    MPA --> GST
    GST --> GPU
    GST --> AUD
    IN --> NIC
    SEM -- "HTTP" --> NIC
    RTSP -- "RTSP" --> NIC
    NIC <--> HE
    NIC <--> REST

    %% invisible links below only keep the layers in order
    PSI & CAC & TP & BUF & SEM & RTSP ~~~ IN & DMX & CA
    GST ~~~ KBD & GPU & AUD & NIC

    classDef app fill:#d6e4ff,stroke:#2f5fb3,color:#0b1f44
    classDef al fill:#d9f2e3,stroke:#2e8b57,color:#0d2b1a
    classDef pal fill:#fff1cc,stroke:#c08a00,color:#3a2a00
    classDef hal fill:#f3dcdc,stroke:#a33b3b,color:#3a0f0f
    classDef ext fill:#eeeeee,stroke:#777777,color:#222222
    class UI app
    class SH,API,ZAP,SEM,RTSP,PSI,CAC,CFG,TP,BUF al
    class IN,DMX,MPA,GST,CA pal
    class NIC,GPU,AUD,KBD hal
    class REST,HE ext
    style APPL fill:#f2f6ff,stroke:#2f5fb3
    style AL fill:#f2fbf6,stroke:#2e8b57
    style PALL fill:#fffaf0,stroke:#c08a00
    style HALL fill:#fdf3f3,stroke:#a33b3b
    style EXT fill:#f7f7f7,stroke:#777777
```

## 2. Modules

Status: **Implemented** = designed in this project; **Third-party** = used as is.

### ARCH-01 Web UI

| | |
|---|---|
| Layer | Applications |
| Status | Implemented (HTML, CSS, JavaScript; single-page application) |
| Responsibility | Presents the receiver to the user and turns key presses into commands. It holds no receiver logic: it does not decide whether a command is allowed, does not merge or time commands, never keeps the key after sending it (the field and its copy are cleared right after `key.set`, and the key is never logged) and never handles the TS. |
| Structure (Model-View-Presenter) | **Model:** read-only copy of the receiver state, built from the `state.get` snapshot and the events. **Views:** passive DOM views: TV view, info banner, channel list, TV guide, key dialog, timeshift bar (offset, LIVE label), language list, volume indicator, message area. **Presenters:** one per view; they handle the keys of their view, send commands, observe the model and update the view. **WebSocket client:** connection with the session token, reconnection every 1 s, `state.get` after every connection, matching of `accepted` / `completed` to the command `id`. |
| Presentation logic | Chooses the message text from the code (message catalog), formats -mm:ss, leaves empty banner fields, shows "Unknown" for an untagged audio language, and runs the presentation timers: banner 5 s, notification 3 s, offset 5 s after a jump. The key dialog is modal: letters and digits go into the field, Backspace deletes, Tab shows or hides, Enter confirms, Esc closes, other keys are ignored. |
| Provides | Nothing to other modules. |
| Uses | ARCH-19 WebSocket API. |
| Thread | JavaScript main thread of the WebKitGTK web content process. |

### ARCH-02 Native Shell and WebKitGTK runtime

| | |
|---|---|
| Layer | Middleware / AL, application runtime |
| Status | Native Shell implemented; WebKitGTK third-party |
| Responsibility | Starts the application: starts the DTV Middleware in the same process, creates the single GTK window with two layers (the GStreamer video output below, a transparent WebKitGTK view above), loads the Web UI from the local HTTP server of ARCH-03 and hands over the session token to the page. It shows no browser controls, binds no reload or navigation keys and disables the context menu. On exit it stops the DTV Middleware in order. When WebKitGTK reports that the web content process has terminated (`web-process-terminated`), the Native Shell reloads the Web UI with the same session token. Exit: the Native Shell catches **Ctrl+Q** as a GTK accelerator before the key reaches the page, so it works in every state (also while the key dialog is open and when the web content process is not running); it does not go over the WebSocket. A close request of the window manager (Alt+F4, end of session) cannot be prevented, so the Shell handles it with the same shutdown order (SC-17), so that TEARDOWN is sent and the keys are erased. |
| Provides | The window and the video layer to ARCH-14. |
| Uses | ARCH-03 (URL, token). |
| Thread | GTK main thread. |

### ARCH-03 Web API server

| | |
|---|---|
| Layer | Middleware / AL, DTV Middleware |
| Status | Implemented |
| Responsibility | Local HTTP server that serves the Web UI files and a WebSocket endpoint on 127.0.0.1. It accepts only a connection with the session token and the Origin of the local server, and one connection at a time (a new authorised connection replaces the old one). It parses JSON messages (`id`, `type`, `payload`), passes commands to ARCH-05, sends `accepted` and `completed` with the same `id`, rejects a command not allowed in the current state with only `completed` (`success: false`, `invalid_state`), sends one event per topic and only codes. On `state.get` it takes the state snapshot and enables event delivery in one step. |
| Provides | ARCH-19 WebSocket API. |
| Uses | ARCH-05. |
| Thread | Control thread (non-blocking I/O in the event loop). |

### ARCH-04 Service and EPG manager

| | |
|---|---|
| Layer | Middleware / AL, DTV Middleware (OTT client) |
| Status | Implemented |
| Responsibility | Downloads the service list (`GET /services`) and the EPG of the current and the next day (`GET /epg?date=`, dates in local time, events overlapping the day included) at start and at midnight local time; retries after 1 minute and then every 5 minutes; keeps the previous data until a download succeeds; treats an empty service list as a failed download; converts event times to local time. It provides the current service list (order, number, name, `service_id`, `rtsp_url`) and the current and next event of a service, and reports list changes (e.g. a removed service). |
| Provides | Service list and EPG queries; events "service list changed", "EPG changed". |
| Uses | ARCH-20 REST API; worker threads for the HTTP requests. |
| Thread | Control thread; HTTP requests on worker threads, results as messages. |

### ARCH-05 Zapper and receiver state machine

| | |
|---|---|
| Layer | Middleware / AL, DTV Middleware |
| Status | Implemented |
| Responsibility | Owns the main receiver state (IDLE, ZAPPING, PLAYING) and decides whether a command is allowed. It runs the start-up order (key dialog at once, service list in the background, first service when both key and list are present), the channel change (next, previous, number, list, guide; in IDLE next and previous count from the last selected service, or from the first one if it is gone), the channel number entry (digits accumulated, confirmed by Enter or 2 s without a key), and the phases of a service start with their time limits; a new channel change aborts the one in progress. It adds up R and F commands within the debounce interval and calls `seek` of the Media Player once. It chooses the audio PID from the PMT and the session language preference. It enables recording only after the key has been verified, and maps failures to error codes. Channel number digits during ZAPPING do not abort the start in progress; only a confirmed number does. While adding up R and F it clamps the running total at every press to the range reachable from the current position (oldest kept moment to live, from `get_state` of the Media Player). |
| Provides | Command handling for ARCH-03; state snapshot and state events. |
| Uses | ARCH-04, ARCH-06, ARCH-07, ARCH-08, ARCH-10, ARCH-12 (opens the input), ARCH-13 (opens the live PID channels and section filters). |
| Thread | Control thread. |

### ARCH-06 RTSP client and reconnect

| | |
|---|---|
| Layer | Middleware / AL, DTV Middleware |
| Status | Implemented |
| Responsibility | RTSP 1.0 session with OPTIONS, SETUP, PLAY and TEARDOWN: opens the `rtsp_url` unchanged, chooses the UDP client ports, sends `X-Subscriber-Id`, applies 3 s per request, sends keepalive OPTIONS at half the session timeout, or every 30 s by default when the server gives no timeout. It owns the reception state (RECEIVING, RECONNECTING): it detects an interruption after 5 s without packet groups from the DTV SDK or after two failed keepalives, and makes at most 3 restore attempts (TEARDOWN best effort, wait 1, 2, 4 s, SETUP and PLAY, then the start checks of ARCH-05). It measures the 2 s for the first packet group after PLAY. After the third failed attempt the reception state becomes STOPPED. A restore attempt also fails when the first ECM gives another control word than the one in use (reported by ARCH-08). |
| Provides | Session open, close and events "session ready", "stream interrupted", "restored", "restore failed". |
| Uses | ARCH-21 RTSP / RTP interface; `first-data` and `stream-activity` from ARCH-12. |
| Thread | Control thread (non-blocking TCP). |

### ARCH-07 PSI parser

| | |
|---|---|
| Layer | Middleware / AL, DTV Middleware |
| Status | Implemented |
| Responsibility | Parses the PAT and the PMT delivered by the section filters (already CRC-checked). PAT: exactly one program with `program_number` equal to the `service_id` of the requested service, otherwise `unexpected_pat` or `service_mismatch`. PMT: video `stream_type` 0x1B, audio 0x0F with language from tag 0x0A (`und` when missing), CA descriptor 0x09 with CA_system_ID 0xF123 and CA_PID, PCR_PID; missing mandatory element is `unsupported_stream`; other streams are ignored. After the start it only checks `version_number` and logs a change. |
| Provides | Service components (video PID, audio PIDs with languages, CA_PID, PCR_PID). |
| Uses | Sections from the live input of ARCH-13. |
| Thread | Control thread. |

#### How ARCH-07 parses the PAT and the PMT

The software DEMUX (ARCH-13) delivers each table as one complete section with a valid CRC32 and `current_next_indicator` = 1. The PSI parser then works through the section as follows.

**PAT (PID 0x0000)**

1. Check that the section is a PAT (`table_id` 0x00) and is a single section; otherwise discard it and wait for the next repetition.
2. Walk the program loop from after the section header up to the CRC: every entry gives a `program_number` and a PID.
3. Skip the entry with `program_number` 0 (it points to network information, not to a service).
4. Count the remaining entries: if there is not exactly one program, report `unexpected_pat`.
5. Compare its `program_number` with the `service_id` of the requested service: if they differ, report `service_mismatch`.
6. Take the PID of that entry as the PMT PID and hand it to the Zapper, which opens a section filter on it in the DEMUX.

**PMT (PMT PID)**

1. Check that the section is a PMT (`table_id` 0x02), is a single section and has the same `program_number` as the PAT; store its `version_number`.
2. Read the `PCR_PID`.
3. Walk the program descriptors (their total length is given in the section): for every descriptor read its tag and length; for the CA descriptor (tag 0x09) check that the CA system is 0xF123 and take the CA_PID (the PID of the ECM); skip all other descriptors by their length.
4. Walk the elementary stream loop up to the CRC: every entry gives a stream type, a PID and the length of its descriptors.
   - Stream type 0x1B (H.264 video): the first one becomes the video PID.
   - Stream type 0x0F (AAC audio): add it to the audio list; in its descriptors look for the language descriptor (tag 0x0A) and take the first three-letter language code; without it the language is `und` ("Unknown").
   - Any other stream type: ignore it and skip its descriptors.
5. If there is no video stream, no audio stream or no valid CA descriptor, report `unsupported_stream`.
6. Hand the result to the Zapper: video PID, audio PIDs with languages, CA_PID, PCR_PID. The Zapper chooses the audio PID and CA control opens the ECM section filter on the CA_PID.

**Later repetitions:** the PAT and the PMT keep arriving every 500 ms; the parser only compares the `version_number` of the PMT and logs a change (the PMT is static for the service).

**Robustness:** every length read from the section is checked against the end of the section; a length that points beyond it makes the section invalid, it is discarded and the receiver waits for the next repetition.

### ARCH-08 CA control

| | |
|---|---|
| Layer | Middleware / AL, DTV Middleware |
| Status | Implemented |
| Responsibility | Connects the receiver logic with the CA SDK. It checks the form of a confirmed key (exactly 16 characters from A-Z, a-z, 0-9; otherwise `invalid_key_format`, without Argon2id) and then calls `set_seed` on a worker thread; opens the section filter on the CA_PID; passes every ECM section (`table_id` 0x80) to `process_ecm` without interpreting it; maps the results: `CA_OK` = control word ready, `CA_INVALID_AUTH` = `key_invalid`, `CA_INVALID_DATA` = ECM discarded until the next repetition. After the control word is obtained it only checks repetitions (a different `crypto_period_id` is logged and ignored). It calls `clear_cw` on a service change and `reset` on `key_invalid` and at exit. During a restore attempt the first ECM is processed again: `CA_OK` (same control word) lets the attempt continue, `CA_CW_CHANGED` makes it fail. `set_seed` returning `CA_ERROR` gives `internal_error` (dialog stays open). `reset` erases the user key and the control word (`key_invalid`, exit); `clear_cw` erases only the control word (service change, failed start, service removed, end after `reconnect_failed`). |
| Provides | Events "control word ready", "key invalid". |
| Uses | ARCH-24 CA SDK API. |
| Thread | Control thread; `set_seed` on a worker thread. |

### ARCH-09 Configuration loader

| | |
|---|---|
| Layer | Middleware / AL, DTV Middleware |
| Status | Implemented |
| Responsibility | Reads the read-only JSON configuration file at start (fixed path, overridable on the command line), validates it and provides the values to the modules: Subscriber ID, salt and Argon2id parameters (to the CA SDK through `init`), REST base URL, local port, time limits, buffer limits. A missing or invalid file, a value outside its allowed range, `init` rejected by the CA SDK or a local HTTP port in use stop the start; the error goes to the log and the standard error output. |
| Provides | Configuration values. |
| Uses | ARCH-27 configuration file format. |
| Thread | Main thread at start, before the other threads start. |

### ARCH-10 Media Player (custom)

| | |
|---|---|
| Layer | Middleware / AL, Media Player |
| Status | Implemented |
| Responsibility | Plays the service from the timeshift buffer. It owns the buffer (ARCH-11), the playback position and the PLAYING substates LIVE, PAUSED and TIMESHIFT. Its feeding thread reads packet groups at the playback position only while the media pipeline requests data, has them descrambled by the CA SDK and pushes them into the playback input of the software DEMUX, which hands the elementary streams to the media pipeline. It performs the descrambling check at the start (first video packet with `payload_unit_start_indicator` = 1 starts with 00 00 01), executes pause, resume, seek (to the last random access point at or before the target), go live and audio selection, moves the position to the oldest kept moment when it is overwritten, restores the substate after a reconnect, computes the offset from live, and keeps the volume and mute state of the session and applies them to every new pipeline. A jump while paused prerolls the pipeline so that the picture at the new position is shown, then stays paused. |
| Provides | ARCH-25 Media Player API: `open(service_id, video_pid, audio_pids, audio_pid)`, `append` (record channel), `mark_reconnect`, `pause`, `resume`, `seek(offset_s)`, `go_live`, `select_audio(audio_pid)`, `set_volume(level)`, `set_mute(on)`, `get_state`, `close`; events `done`, `descrambling-check`, `first-frame`, `state-changed`, `position`, `end-of-buffer`, `error`. |
| Uses | ARCH-11, ARCH-13 (playback input), ARCH-14, ARCH-15. |
| Thread | Commands on the control thread; feeding on its own feeding thread. |

### ARCH-11 Timeshift buffer and index

| | |
|---|---|
| Layer | Middleware / AL, Media Player |
| Status | Implemented |
| Responsibility | RAM ring buffer of whole TS packets as received (scrambled, with PAT, PMT, ECM and all audio streams) for the last 30 minutes, with a hard limit of 2.4 GB; the oldest data is dropped first. The index holds the arrival time of every packet group (monotonic clock), the positions of packets with `random_access_indicator` = 1, discontinuity markers for single packet losses (passed on with the `discont` flag, no flush) and for reconnects (DEMUX playback input and pipeline flushed when playback crosses them). It is accessed through a storage interface, so that a disk-based buffer can replace it. It is deleted on a service change and at exit, and kept during a reconnect. |
| Provides | Write (append a packet group), read at a position, find random access point, oldest and newest position, offset between two positions. |
| Uses | — |
| Thread | Written on the receive thread, read on the feeding thread, queried on the control thread; it is the only data structure shared between threads. |

### ARCH-12 DTV SDK: IP input

| | |
|---|---|
| Layer | Platform / PAL / OS, DTV SDK |
| Status | Implemented |
| Responsibility | Opens the UDP socket on the client port, receives RTP datagrams (payload type 33), reorders them by sequence number within a 100 ms window, discards duplicates and late packets, removes the RTP header and passes groups of TS packets with their arrival time to the live input of the software DEMUX. It reports `first-data` and `stream-activity` (for the time limits of ARCH-06). When it confirms a loss it ends the current group and marks the next group with a discontinuity flag. It reports only explicit socket errors and holds no session timers or stream state. |
| Provides | ARCH-22 DTV SDK API: `input_open`, `input_close`; events `first-data`, `stream-activity`, `socket-error`; packet groups to ARCH-13. |
| Uses | Linux sockets. |
| Thread | Receive thread. |

### ARCH-13 Software DEMUX

| | |
|---|---|
| Layer | Platform / PAL / OS (separate component; software replacement of the hardware DEMUX block) |
| Status | Implemented |
| Responsibility | The one demultiplexer of the receiver, with two inputs (the signal-path model of a DTV SDK: input, parser, PID channels). **Live input** (from the IP input): the **record channel** passes every packet group of the service, still scrambled, with arrival time and discontinuity flag to `append` of the Media Player (without blocking); **section filters** (PAT on PID 0x0000, PMT, ECM on the CA_PID) assemble sections, check the CRC32 and `current_next_indicator` and put complete sections into a bounded queue of 16 to the control thread (the newest is dropped when full). **Playback input** (descrambled TS from the Media Player): the **video and audio PID channels** pass only the selected PIDs, assemble PES packets, take PTS and DTS, and hand the H.264 and AAC elementary streams with timestamps to the media pipeline; `select_audio` switches the audio PID channel; `playback_flush` restarts the timestamp base after a jump, go live, a reconnect marker or an audio change. |
| Provides | ARCH-29 DEMUX API. |
| Uses | ARCH-14 (`push_video`, `push_audio`). |
| Thread | Live input on the receive thread (sections consumed on the control thread); playback input on the feeding thread; channel set-up on the control thread. |

### ARCH-14 DTV SDK: media pipeline adapter

| | |
|---|---|
| Layer | Platform / PAL / OS, DTV SDK |
| Status | Implemented (adapter); GStreamer third-party |
| Responsibility | Hides GStreamer behind a small interface. GStreamer is used only as A/V SDK: video branch `appsrc` (H.264 elementary stream) → parser → SW video decoder → video sink in the lower layer of the Shell window; audio branch `appsrc` (AAC elementary stream) → parser → SW audio decoder → `volume` → audio sink; audio and video synchronised by the timestamps set by the DEMUX. Operations: `create`, `play`, `pause`, `flush(all or audio)`, `destroy`, `set_volume(0.0-1.0)`, `set_mute`, `push_video` and `push_audio` (from the DEMUX on the feeding thread). Events: `first-frame`, `flush-done`, `state-changed`, `underrun`, `error`. It keeps no state between pipelines. It does not demultiplex. |
| Provides | ARCH-23 media pipeline API. |
| Uses | GStreamer. |
| Thread | Called from the control and feeding threads; GStreamer streaming threads are internal. |

### ARCH-15 CA SDK

| | |
|---|---|
| Layer | Platform / PAL / OS |
| Status | Implemented (software equivalent of a vendor CA SDK) |
| Responsibility | Holds the user key and the control word and does all cryptography. `init` (Subscriber ID, salt, Argon2id parameters); `set_seed` (Argon2id: 19 MiB, 2 iterations, parallelism 1, 16-byte output); `process_ecm` (AES-128-GCM decryption of the ECM with the user key, control word cached for the service); `descramble` (AES-128-CBC per TS packet following DVB-CISSA, fixed IV, full 16-byte blocks of the payload, remainder clear, `transport_scrambling_control` set to 00); `clear_cw`; `reset` (overwrites the key memory with zeros). Results: `CA_OK`, `CA_CW_CHANGED`, `CA_INVALID_AUTH`, `CA_NO_KEY`, `CA_INVALID_DATA`, `CA_ERROR`. It knows nothing about the UI, RTSP, the buffer or GStreamer. |
| Provides | ARCH-24 CA SDK API, reached through the CA interface of the DTV SDK. |
| Uses | OpenSSL 3.2+ (or OpenSSL with libargon2). |
| Thread | `set_seed` on a worker thread; `process_ecm`, `clear_cw`, `reset` on the control thread; `descramble` on the feeding thread (see ARCH-16 for the ordering rule). |

## 3. Signal paths (ARCH-17)

### 3.1 Data path

```mermaid
flowchart LR
    HE["Headend"] -- "1 RTP/UDP datagrams" --> IN["IP input<br/>reorder, strip RTP"]
    IN -- "2 TS packet groups + arrival time" --> DLIVE["Software DEMUX<br/>live input: record channel"]
    DLIVE -- "3 scrambled TS (producer)" --> BUF[("Timeshift buffer<br/>+ index")]
    BUF -- "4 read at position (consumer)" --> TP["Media Player<br/>feeding thread"]
    TP -- "5 scrambled TS" --> CA["CA SDK<br/>descramble"]
    CA -- "6 clear TS" --> TP
    TP -- "7 clear TS on need-data" --> DPLAY["Software DEMUX<br/>playback input: video and audio PID channels, PES"]
    DPLAY -- "8 H.264 ES + PTS/DTS" --> VD["SW video decoder (GStreamer)"]
    DPLAY -- "8 AAC ES + PTS, selected audio" --> AD["SW audio decoder + volume (GStreamer)"]
    VD -- "9 frames" --> VL["Video layer of the window (GPU)"]
    AD -- "9 samples" --> SPK["Audio output"]
```

| Step | Standard | Data type |
|---|---|---|
| 1 | RTP over UDP (RFC 3550, payload type 33) | Datagrams of 7 × 188 B TS packets (1316 B payload) |
| 2–3 | MPEG-TS (ISO/IEC 13818-1) | Groups of scrambled 188 B TS packets with arrival time |
| 4–5 | MPEG-TS | Scrambled TS packets read from the buffer |
| 6–7 | AES-128-CBC, DVB-CISSA style | Clear TS packets (`transport_scrambling_control` 00) |
| 8 | PES (ISO/IEC 13818-1) | H.264 elementary stream (Annex B) and AAC elementary stream (ADTS) with PTS/DTS |
| 9 | — | Decoded video frames (YUV) and audio samples (PCM) |

The buffer decouples the producer (receive thread, steps 1-3) from the consumer (feeding thread, steps 4-8); the media pipeline sets the pace of the consumer with need-data and enough-data. One software DEMUX serves both sides: its live input fills the buffer, its playback input feeds the decoders. Treatment of the content in the buffer: the stream is stored **scrambled**, exactly as received (step 3); it is descrambled **only on read**, in the consumer (steps 5-6), so clear content never enters the buffer; recording starts only after the key has been verified on the ECM, and keys are never stored in the buffer.

### 3.2 Metadata path

```mermaid
flowchart LR
    HE["Headend"] -- "1 TS in RTP" --> IN["IP input"]
    IN -- "2 TS packets" --> SF["Software DEMUX, live input:<br/>section filters PAT, PMT, ECM, CRC32"]
    SF -- "3 sections (bounded queue)" --> PSI["PSI parser"]
    SF -- "3 ECM sections" --> CAC["CA control"]
    CAC -- "4 process_ecm" --> CA["CA SDK"]
    PSI -- "4 PIDs, audio languages" --> ZAP["Zapper"]
    REST["OTT MW REST"] -- "1 service list, EPG (JSON)" --> SEM["Service and EPG manager"]
    SEM -- "2 services, events" --> ZAP
    ZAP -- "5 state, services, EPG, languages" --> API["Web API"]
    API -- "6 events (WebSocket)" --> UI["Web UI"]
    UI -- "7 OSD: banner, lists, guide" --> OSD["OSD layer of the window"]
```

### 3.3 Control path

```mermaid
flowchart LR
    KB["Keyboard (HMI)"] -- "1 key event" --> UI["Web UI<br/>Presenter"]
    UI -- "2 command" --> API["Web API"]
    API -- "3 accepted" --> UI
    API -- "4 command" --> ZAP["Zapper and state machine"]
    ZAP -- "5a SETUP, PLAY, TEARDOWN" --> RTSP["RTSP client"]
    RTSP -- "RTSP" --> HE["Headend"]
    ZAP -- "5b open input" --> IN["IP input (DTV SDK)"]
    ZAP -- "5b live PID channels, section filters" --> DMX["Software DEMUX"]
    ZAP -- "5c set_seed, clear_cw, reset" --> CAC["CA control"]
    ZAP -- "5d open, pause, seek, go_live, select_audio" --> TP["Media Player"]
    TP -- "6 playback_select, select_audio, playback_flush" --> DMX
    TP -- "6 create, play, pause, flush, set_volume" --> MPA["Media pipeline"]
    MPA -. "7 first-frame, flush-done, state-changed, error" .-> TP
    TP -. "8 first-frame, position, end-of-buffer, error" .-> ZAP
    ZAP -. "9 completed, events" .-> API
    API -. "10 completed, events" .-> UI
```

### 3.4 Routes per use case

Notation (source, sink) of a demultiplexing stage: d = direct (live network input, or straight to the decoders), m = memory (the timeshift buffer). Both stages are inputs of the one software DEMUX (ARCH-13): the live input (source d) and the playback input (source m, sink d = the decoders). Live TV has no direct route to the decoders.

| Use case | Route | Description |
|---|---|---|
| Service start, before the key is verified | (d) | Section filters only (PAT, PMT, ECM); nothing is recorded. |
| Live TV (LIVE) | (d,m) + (m,d) | Recording continues; playback reads at the end of the buffer. |
| Pause (PAUSED) | (d,m) | Recording continues; the pipeline is paused, nothing is read. |
| Resume timeshift (TIMESHIFT), jumps, audio change | (d,m) + (m,d) | Recording continues; playback reads at the playback position. |
| Stream interruption | (m,d) | No recording; playback continues while buffered content remains. |
| Recording (PVR) | — | Not supported. |

## 4. Thread model (ARCH-16)

| Thread | Runs | Communicates with the control thread by |
|---|---|---|
| GTK main | Native Shell, window, video layer | messages |
| Control | Event loop with one message queue: ARCH-03 to ARCH-08, command handling of ARCH-10, all timers | — |
| Receive | ARCH-12, live input of ARCH-13, buffer write | section queue, packet-group arrival messages |
| Feeding | ARCH-10 feeding: buffer read, `descramble`, playback input of ARCH-13, hand-over of the elementary streams to the pipeline | messages (position, end of buffer, check result) |
| Workers | `set_seed` (Argon2id), REST requests | result messages |
| GStreamer streaming | inside the media pipeline | pipeline events, translated to messages by ARCH-14 |
| Web content process | ARCH-01 (separate WebKit process) | WebSocket only |

Rules:

1. The receiver state is changed only on the control thread; no other thread changes it directly, so the state machine needs no locks and events are processed in order.
2. The timeshift buffer and its index are the only data structure shared between threads; every access is synchronised by one mutex. Under the lock only one packet group is appended or copied, or the index is read; descrambling, I/O and calls to the media pipeline are never done under the lock.
3. The control word is shared between the control thread (`process_ecm`, `clear_cw`, `reset`) and the feeding thread (`descramble`) without a lock, only by ordering, which the DTV Middleware guarantees: (a) `process_ecm` writes the control word only when none is cached, which is only during ZAPPING, before `open` of the Media Player, so before the feeding thread exists; (b) during a restore, `process_ecm` only compares the new control word with the cached one and never changes it (`CA_CW_CHANGED` keeps the old one); (c) `clear_cw` and `reset` are called only after `close` of the Media Player has returned, that is after the feeding thread has stopped (channel change, end after `reconnect_failed`, exit); `key_invalid` happens before `open`, when no feeding thread runs. So the control word never changes while `descramble` can use it. The order `close` of the Media Player first, then `clear_cw` or `reset`, applies on every path: channel change (SC-03, SC-04), failed start after `open` (`descrambling_failed`, `pipeline_error`, SC-05), media pipeline failure during playback, service removed (SC-15), end of playback after `reconnect_failed` (SC-13) and exit (SC-17). `reset` erases the user key **and** the control word (used at `key_invalid` and at exit); `clear_cw` erases only the control word (used on every other path, so the entered key stays valid).
4. Callbacks of the DTV SDK, the DEMUX and GStreamer never block and never read the buffer or descramble.

## 5. Receiver state machine (ARCH-18)

| State | Owner | Meaning |
|---|---|---|
| IDLE | ARCH-05 | Nothing is playing: no RTSP session, no buffer. The key dialog may be open (at start, after `key_invalid`). |
| ZAPPING | ARCH-05 | Service start: RTSP set-up, first data, PAT and PMT, ECM and key verification, descrambling check, start of recording and playback, until the first picture. |
| PLAYING | ARCH-05 | Stream established and playback active. |
| LIVE / PAUSED / TIMESHIFT | ARCH-10 | Substates of PLAYING: at the end of the buffer / pipeline paused / behind live. |
| RECEIVING / RECONNECTING / STOPPED | ARCH-06 | Independent reception state while PLAYING; STOPPED after the third failed restore attempt (no further attempts). |

The state diagrams (main states ST-01, substates of PLAYING ST-01a, reception state ST-01b), the transition table, the phases of ZAPPING (ST-02) and the key state (ST-03) are in `06-sequences.md`, section 1.

There is no error state: after an error the receiver stays in PLAYING if something is still playing from the buffer, otherwise it goes to IDLE.

## 6. Errors and time limits

All time limits are configuration values on the receiver side.

| Phase or check | Limit | Measured by | Error code |
|---|---|---|---|
| RTSP SETUP / PLAY response | 3 s per request | ARCH-06 | `rtsp_setup_failed` |
| RTSP OPTIONS (keepalive) response | 3 s per request | ARCH-06 | failed keepalive |
| First packet group after PLAY | 2 s | ARCH-06 | `no_stream` |
| PAT and PMT after the first packet group | 2 s | ARCH-05 | `pat_pmt_timeout` |
| PAT content | — | ARCH-07 | `unexpected_pat`, `service_mismatch` |
| PMT content | — | ARCH-07 | `unsupported_stream` |
| Valid ECM after the PMT | 2 s | ARCH-05 | `ecm_timeout` |
| ECM authentication | — | ARCH-08 | `key_invalid` |
| Descrambling check after the key verification | 2 s | ARCH-05 (result from ARCH-10) | `descrambling_failed` |
| Media pipeline failure (start or playback) | — | ARCH-10 (reported to ARCH-05) | `pipeline_error` |
| Key processing (`set_seed` fails) | — | ARCH-08 | `internal_error` |
| Missing or invalid `rtsp_url` | — | ARCH-05 | `service_unavailable` |
| Stream interruption | 5 s without packet groups, or 2 failed keepalives | ARCH-06 | starts restore |
| Restore attempts | 3 attempts, waits 1, 2, 4 s | ARCH-06 | `reconnect_failed` |
| TEARDOWN at exit | 1 s, best effort | ARCH-06 | — |
| Channel number entry | 2 s without a key | ARCH-05 | — |
| R / F debounce | 400 ms (constant) | ARCH-05 | — |

The DTV Middleware sends only codes; the Web UI chooses the text from the message catalog. The specific cause of every failure is written to the log.

## 7. Platform adaptation

| Platform dependency | Behind | Can be replaced without changing the DTV Middleware |
|---|---|---|
| Network reception (UDP, RTP) | ARCH-12 IP input | e.g. multicast input or a file input for tests |
| Demultiplexing | ARCH-13 software DEMUX (ARCH-29 API) | e.g. a hardware DEMUX of a DTV SoC with the same input and PID channel interface |
| Decoding and rendering | ARCH-14 media pipeline adapter (elementary streams in) | e.g. another media framework or hardware decoders |
| Cryptography and keys | ARCH-15 CA SDK interface | e.g. a vendor CA SDK or a secure element |
| Buffer storage | ARCH-11 storage interface | e.g. a disk-based buffer |
| Web runtime | ARCH-02 | e.g. another embedded browser with the same WebSocket API |

## 8. Design rationale

| Topic | Choice | Reason |
|---|---|---|
| Process model | One process, one window, video below and transparent web view above | Composition under the control of the application, no extra IPC; layers are separated by interfaces, not by processes. |
| UI to middleware | Local WebSocket with token and Origin check | Two-way asynchronous commands and events; the middleware can be tested without the UI. |
| Media Player block | Separate custom Media Player | "What is watched" (DTV Middleware) is separated from "how it is played"; one owner of the buffer and the position. |
| DEMUX | One software DEMUX, a separate component in Platform / PAL / OS, with a live input (record channel, section filters) and a playback input (video and audio PID channels, PES) | No double parsing; maps to the signal-path objects of a DTV SDK (input, parser, PID channel); the audio PID is selected in the receiver's own DEMUX, so GStreamer is a pure A/V SDK (parser, decoder, volume, output). |
| Live through memory | No direct route to the decoders | One path for all use cases, no switch of source on pause or resume; descrambling always on read. |
| Content protection | ECM-lite: user key, ECM, control word; DVB-CISSA-style scrambling | Follows the CAS key hierarchy as far as the task needs; every packet is independent, which suits random access in the buffer. |
| Buffer index | Arrival time and random access points | Independent of PCR jumps and reconnect gaps; every jump starts on a clean picture. |
| Threads | One control thread with a message queue | Deterministic order of events, no locks in the state machine; the UI is never blocked. |
| Web UI | Model-View-Presenter | The model is changed only by middleware events; presentation logic is testable without a DOM. |

## 9. APIs and interfaces

The APIs and interfaces are specified in `design/api/` (Markdown tables and JSON examples, no code).

| ID | API / interface | File | Between |
|---|---|---|---|
| ARCH-19 | WebSocket API | `api/ws-api.md` | ARCH-01 and ARCH-03 |
| ARCH-20 | REST API | `api/rest-api.md` | ARCH-04 and the OTT MW REST server |
| ARCH-21 | RTSP / RTP interface | `api/rtsp-rtp-interface.md` | ARCH-06 / ARCH-12 and the headend |
| ARCH-22 | DTV SDK API (IP input) | `api/dtv-sdk-api.md` | ARCH-05 / ARCH-06 and ARCH-12 |
| ARCH-23 | Media pipeline API | `api/media-pipeline-api.md` | ARCH-10 / ARCH-13 and ARCH-14 |
| ARCH-24 | CA SDK API | `api/ca-sdk-api.md` | ARCH-08 / ARCH-10 and ARCH-15 |
| ARCH-25 | Media Player API | `api/player-api.md` | ARCH-05 and ARCH-10 |
| ARCH-26 | Headend interface | `api/headend-interface.md` | receiver and the simulated headend |
| ARCH-27 | Configuration file format | `api/config-file.md` | ARCH-09 and the configuration file |
| ARCH-28 | Log format | `api/log-format.md` | all receiver modules and the tests |
| ARCH-29 | DEMUX API | `api/demux-api.md` | ARCH-05 / ARCH-07 / ARCH-08 / ARCH-10 / ARCH-12 and ARCH-13; ARCH-13 and ARCH-14 |
