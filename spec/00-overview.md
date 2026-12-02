# 00 Overview

Project: **SDTV1 · M12 Broadband Managed IPTV receiver: multilingual protected timeshift**, variant **Linux + Web**.

## 1. Purpose and scope

The receiver plays a scrambled MPEG-TS service that is delivered on request as RTP over a managed IP network. For such a service it supports:

- entry of the user's key (seed);
- selection of the audio language, including for content that is already buffered;
- timeshift (pause, resume, jumps back and forward, return to live) with a defined treatment of the buffered content;
- a demonstration of playback with the correct key and rejection with a wrong key.

Mandatory supporting functions: live TV zapper, info banner on service change, volume control and mute, EPG (TV guide), and the keyboard used as a remote control.

Technical basis:

- the stream is requested with RTSP and delivered as MPEG-TS over RTP/UDP unicast;
- PAT and PMT are parsed from the TS by the receiver;
- the service list and the EPG are fetched from an OTT middleware REST server.

This phase produces the specification, the design and the test specification only; no production code is written. The documents also serve as a handoff archive from which the implementation can be generated later (see `HANDOFF-draft.md`).

## 2. System context and boundary

```mermaid
flowchart LR
    User(["User"])
    Screen(["Screen and speakers"])

    subgraph Receiver ["Receiver (system under specification)"]
        RX["IPTV receiver<br/>(Linux + Web host software;<br/>layers: see section 4)"]
        CFG[("Configuration file (read-only, read at start)<br/>Subscriber ID, salt, KDF parameters,<br/>REST URL, port, timeouts")]
    end

    subgraph Headend ["Headend (simulated test environment)"]
        REST["OTT MW REST server<br/>GET /services, GET /epg"]
        STR["Streaming server<br/>RTSP + RTP/UDP"]
    end

    User -- "keyboard (remote control)" --> RX
    RX -- "video and audio, OSD" --> Screen
    RX <-- "HTTP/JSON: service list, EPG" --> REST
    RX -- "RTSP: OPTIONS, SETUP, PLAY, TEARDOWN" --> STR
    STR -- "scrambled MPEG-TS over RTP/UDP unicast" --> RX
    CFG --> RX
```

| | Element | Role |
|---|---|---|
| **Inside the boundary: implemented in this project** | Web UI, Native Shell, DTV Middleware, Media Player, DTV SDK, Software DEMUX, CA SDK | Specified by HLR, FR and TR and designed in `design/`; placed in the layers in section 4. |
| **Inside the boundary: third-party** | GTK, WebKitGTK, GStreamer, crypto and network libraries, Linux OS and drivers | Components the receiver is built on; their required capabilities are stated as TR. |
| **Outside the boundary** | Headend: OTT MW REST server and streaming server | Simulated for development and testing. It has no requirements of its own, but it is fully described as the test environment in `design/api/headend-interface.md`. A real headend with the same interface can replace it. |
| | Hardware (CPU, GPU, network interface, audio output, display, keyboard) | Physical execution platform. |
| | FFmpeg and ffprobe | Development tools for preparing and independently inspecting the clear test media; not part of the receiver. |

**Inputs:** key presses; the service list and EPG (JSON over HTTP); scrambled MPEG-TS over RTP; the receiver configuration.
**Outputs:** video and audio; the on-screen display (OSD); RTSP requests; REST requests.

## 3. MVP and extensions

### 3.1 MVP (mandatory)

| Function | Short description |
|---|---|
| Key entry | Masked entry of a 16-character alphanumeric seed. The receiver derives the user key and verifies it on the ECM of the service. |
| Protected playback | Playback with the correct key; rejection of a wrong key with a clear message and a retry. |
| Timeshift | 30-minute RAM buffer of scrambled TS; pause and resume; jumps of 10 s back and forward; return to live; offset from live shown as `-mm:ss` while pausing or seeking. |
| Audio language | Selection among the audio PIDs of the service, also for buffered content; session preference applied to the next services. |
| Live zapper | Next and previous channel (wrap-around), channel number entry, service list panel. |
| Info banner | Basic banner after each service change (number, name, current and next event), hidden after 5 s. |
| Volume and mute | Volume 0-100 in steps of 5, mute. |
| EPG | Grid of all services over the current day, with event details. |
| Keyboard as remote control | Fixed key map. |
| Stream interruption | Automatic reconnect with up to 3 attempts; playback from the buffer continues during the interruption. |
| Error handling | Defined error codes and user messages for every failing phase. |

### 3.2 Extensions (outside the MVP)

- Disk-backed timeshift buffer behind the same storage interface.
- Extended info banner (event description, audio languages, subtitles, key state).
- Subtitles (no key is assigned in the MVP).
- Encryption of the clear remainder of the TS payload (residual termination).
- CW rotation, even/odd key parity, EMM and service key (full CAS key hierarchy).
- TV guide showing more than the current day.
- Dynamic changes of the PMT during playback (e.g. audio languages added or removed).
- Permanent display of the offset from live.

### 3.3 Out of scope

Real operator infrastructure, IP multicast and IGMP, RTP retransmission and FEC, more than one service per stream, localisation of the UI (the UI is English only), persistence of preferences across sessions, production-grade content protection, and hardware tuner, demultiplexer or CA blocks.

## 4. Mapping to the host software stack

The receiver runs as **one native process with one application window**. The window has two layers: GStreamer video output in the lower layer and a transparent WebKitGTK view (the OSD with the Web UI) in the upper layer. The Web UI talks to the DTV Middleware only through a WebSocket on the loopback interface, authorised by a session token that the Native Shell hands over.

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

Status: **Implemented** = specified and designed in this project; **Third-party** = existing component that is used; **Simulated** = software equivalent of a hardware or vendor component.

The receiver has no RF front-end (tuner, demodulator) and no hardware demultiplexer, descrambler or decoders: the network interface replaces the front-end, and the other hardware blocks are replaced by software blocks in Platform / PAL / OS: one software DEMUX (live input and playback input), the software CA SDK, and the SW video and audio decoders of GStreamer. These blocks of the generic Drivers / HAL layer are therefore not shown.

| Layer | Block | Realisation | Status |
|---|---|---|---|
| Applications | Live TV App | Web UI: TV view, info banner, service list, EPG, key dialog, timeshift controls. It only forwards user intents (one command per key press) and shows results. | Implemented |
| Middleware / AL | Application runtime | WebKitGTK loads and displays the Web UI. | Third-party |
| | | Native Shell: creates the window and the video and OSD layers, starts the runtime, loads the UI from the local HTTP server and hands over the session token. | Implemented |
| | DTV Middleware | Web API (local HTTP server and WebSocket); service and EPG manager (OTT client); zapper and receiver state machine (IDLE, ZAPPING, PLAYING); RTSP client and reconnect; PSI parser (PAT, PMT); CA control (ECM, key check); choice of the audio PID. | Implemented |
| | Media Player | Media Player (custom): owner of the timeshift buffer and its index, the playback position and the PLAYING substates (LIVE, PAUSED, TIMESHIFT); feeding thread; control of the media pipeline, volume, mute and audio PID. | Implemented |
| | UI frameworks | GTK for the Shell window; the Web UI uses no framework. | Third-party |
| Platform / PAL / OS | OS in the small | Linux kernel, POSIX threads, sockets, monotonic clock. | Third-party |
| | Common libraries | GTK, GLib, libsoup 3 (HTTP and WebSocket), json-glib, OpenSSL 3.2+ (AES, AES-GCM, Argon2id). | Third-party |
| | DTV SDK | Thin project interface: IP input (RTP/UDP reception, reordering, removal of the RTP header), adapter to the GStreamer media pipeline, CA interface to the CA SDK. | Implemented |
| | Software DEMUX | Separate component, software replacement of the hardware DEMUX: live input (record channel to the timeshift buffer, PAT, PMT and ECM section filters) and playback input (video and audio PID channels, PES assembly, PTS/DTS, elementary streams to the decoders). | Implemented |
| | A/V SDK | GStreamer used only for elementary streams: H.264 and AAC parsers, SW video decoder, SW audio decoder, `volume` element, video and audio sinks. It does not demultiplex. | Third-party |
| | CA SDK | Software CA SDK: user key derivation, ECM processing (CW), CISSA-style descrambling. | Implemented (simulates a vendor CA SDK) |
| Drivers / HAL | GPU | DRM/KMS and Mesa; composition of the video and OSD layers. | Third-party |
| | HMI | Keyboard through the kernel input driver. | Third-party |
| | I/O | Ethernet NIC, audio output (ALSA). | Third-party |

## 5. Treatment of the content in the buffer

The data, metadata and control paths are specified in `design/04-architecture.md`, section 3.

- The buffer holds whole TS packets of the current service exactly as received: **scrambled**, including PAT, PMT, ECM and **all audio PIDs**.
- Keys are never stored in the buffer. Content is descrambled only on read, for playback, with the CW held in memory by the CA SDK.
- Recording starts only after the key has been verified.
- The buffer keeps the last 30 minutes in RAM (hard limit 2.4 GB) and drops the oldest data first.
- It is indexed by packet arrival time and by random access points (the start of each IDR frame), so every jump starts on a clean picture.
- The buffer is deleted on a service change and on application exit; it is kept during a reconnect of the same service.

## 6. Architectural principles applied

| Principle | Where it appears in the solution |
|---|---|
| **Layered architecture** | Four layers as in section 4. The Web UI holds no logic beyond presentation. The DTV Middleware and the Media Player hold the portable receiver logic. Platform dependencies (network input, demultiplexing, media pipeline, conditional access) are behind the DTV SDK, the software DEMUX and the CA SDK. |
| **Signal path and producer–consumer** | Data, metadata and control take separate paths (`design/04-architecture.md`, section 3). The receive thread (producer) writes into the timeshift buffer without blocking. The feeding thread (consumer) reads only while GStreamer asks for data. The buffer decouples the reception rate from the playback rate. |
| **Asynchronous commands and events** | Every UI command is answered with `accepted` and later `completed` with the same request ID; a command not allowed in the current state is rejected with `invalid_state`. The middleware sends events per topic. One control thread processes all commands, events, timers and worker results from a single queue. Every ZAPPING phase has its own timeout and error code, and a new channel change cancels the one in progress. |
| **Platform adaptation through interfaces** | The DTV SDK (IP input, media pipeline), the software DEMUX (inputs, PID channels, section filters) and the CA SDK (`init`, `set_seed`, `process_ecm`, `descramble`, `clear_cw`, `reset`) are the only paths to the platform. GStreamer, the crypto library or a disk-based buffer can be replaced behind them without changes to the middleware. |

## 7. Assumptions and constraints

- **Execution environment:** Linux (physical machine or VM) with GTK, WebKitGTK and GStreamer. GStreamer must be able to parse and decode H.264/AVC and AAC-LC elementary streams and render video and audio. At least 4 GB of system RAM.
- **Stream:** one service per stream; H.264/AVC up to 1920 x 1080 at 30 fps and 8 Mbps; AAC-LC up to 192 kbps; total bitrate up to 10 Mbps, including all audio PIDs, PSI and ECM.
- **Transport:** RTP payload type 33 (MP2T), 90 kHz clock, 7 TS packets per datagram, unicast. No retransmission and no FEC. RTSP 1.0 with OPTIONS, SETUP, PLAY and TEARDOWN.
- **Headend behaviour:** PAT, PMT and ECM repeated every 500 ms; `random_access_indicator` set on every IDR frame; GOP at most 1 s.
- **Provisioning:** the Subscriber ID, the per-subscriber salt and the KDF parameters are in the receiver configuration. The seed is operator-assigned: 16 characters, A-Z, a-z and 0-9.
- **Security:** the UI channel is bound to 127.0.0.1 and protected by a session token and an Origin check. Content protection is the simplified **ECM-lite** model with **DVB-CISSA-style** scrambling. It is not a production-grade content-protection system. Known limitations: up to 15 bytes at the end of every TS payload stay clear; the IV is fixed; the control word is constant for the whole stream of a service; there is no per-packet authentication.
- **User interface:** English only; preferences (audio language, volume) last only for the session.
- **Limitation:** the structure of a service (its PMT) is taken once at the start; changes during playback (e.g. an added or removed audio language) are logged and ignored.

## 8. Glossary

| Term | Meaning |
|---|---|
| AAC-LC | Advanced Audio Coding, Low Complexity profile. |
| Argon2id | Memory-hard key derivation function used to derive the user key from the seed. |
| CA, CAS | Conditional access (system): control of access to scrambled content through keys. |
| CA descriptor | Descriptor (tag 0x09) in the PMT that identifies the CA system and the PID of the ECM. |
| CISSA | DVB Common IPTV Software-oriented Scrambling Algorithm: AES-128-CBC per TS packet with a fixed IV. |
| CW | Control word: the key that descrambles the TS payload; carried encrypted in the ECM. |
| DEMUX | Demultiplexer: separates TS packets by PID and routes them (to the buffer, to the section parsers, to the decoders). Here one software DEMUX with a live input and a playback input. |
| DTV Middleware | Receiver logic in the Middleware / AL layer: services, EPG, zapping, PSI, CA control, Web API. |
| DTV SDK | Platform interface for the signal path: IP input, media pipeline adapter and CA interface. |
| ECM | Entitlement control message: carries the encrypted CW. |
| ECM-lite | The simplified content-protection model of this project: user key, then ECM, then CW. No EMM, service key, CW rotation or parity. |
| EPG | Electronic programme guide. |
| GOP | Group of pictures: the frames between two random access points. |
| HAL | Hardware abstraction layer (Drivers / HAL). |
| IDR frame | Instantaneous decoder refresh frame: a frame from which decoding can start. |
| LIVE, PAUSED, TIMESHIFT | Substates of PLAYING: watching the live edge, paused display, playing earlier content from the buffer. |
| MPEG-TS | MPEG-2 transport stream of 188-byte packets, each identified by a PID. |
| Native Shell | Native part of the application runtime that creates the window, starts WebKitGTK and hands over the session token. |
| OSD | On-screen display: the UI graphics layer above the video. |
| PAL | Platform abstraction layer (Platform / PAL / OS). |
| PAT, PMT | Program association table and program map table (MPEG-2 PSI). |
| PES | Packetized elementary stream. |
| PID | Packet identifier: 13-bit field in the TS packet header. |
| PSI | Program specific information: PAT, PMT and related tables. |
| RAI | `random_access_indicator`: adaptation field flag that marks the start of an IDR frame. |
| RTP, RTSP | Real-time transport protocol (media) and real time streaming protocol (session control). |
| Seed | The secret the user types (called "key" in the UI); the user key is derived from it. |
| Timeshift buffer | RAM ring buffer of the last 30 minutes of scrambled TS packets with an index. |
| Media Player (custom) | Our media player module (Middleware / AL) that owns the buffer, the playback position and the media pipeline. |
| User key | 128-bit key derived from the seed; decrypts the ECM. |
| ZAPPING | Receiver state during a service change and stream set-up. |

## 9. Document map and ID conventions

| Document | Content | IDs |
|---|---|---|
| `spec/00-overview.md` | Scope, boundary, MVP, stack mapping, glossary | none |
| `spec/01-user-stories.md` | User stories | `US-xx` |
| `spec/02-requirements.md` | High-level, functional and technical requirements | `HLR-xx`, `FR-xx`, `TR-xx` |
| `spec/03-traceability.md` | Traceability matrix: US > HLR > FR > TR > architectural concept > test | none |
| `spec/decisions.md` | Working log of design decisions (history only; not referenced by other documents) | `D-x.y` |
| `design/04-architecture.md` | Layers, modules, interfaces, threads, buffer, states | `ARCH-xx` |
| `design/api/*.md` | APIs (WebSocket, REST, DTV SDK, DEMUX, media pipeline, CA SDK, Media Player) and interfaces (RTSP/RTP, headend, configuration file, log format) | `ARCH-xx` |
| `design/05-scenarios.md` | Usage and error scenarios | `SC-xx` |
| `design/06-sequences.md` | UML sequence diagrams and state diagrams with the transition table | `SQ-xx`, `ST-xx` |
| `design/07-test-spec.md` | Unit, integration and acceptance tests | `T-xx` |
| `HANDOFF-draft.md` | Working version of the handoff: reading order, conventions, what to build, implementation technology | none |

IDs are two-digit and stable (`US-01`, `FR-12`). A removed item keeps its ID and is marked as removed. Every `FR` is verified by at least one `T`.

**Reading order:** `00-overview` > `01-user-stories` > `02-requirements` > `04-architecture` with the APIs > `05-scenarios` > `06-sequences` > `07-test-spec` > `03-traceability`.
