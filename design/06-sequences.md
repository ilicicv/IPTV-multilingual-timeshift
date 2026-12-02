# 06 State diagrams and sequences

State diagrams of the state-dependent behaviour and UML sequence diagrams of the key operations.

## 1. State diagrams

### ST-01 Receiver state machine

The receiver state is shown in three small diagrams: the main states (ST-01), the substates of PLAYING (ST-01a) and the reception state (ST-01b). The substates and the reception state are independent of each other and exist only while the main state is PLAYING. The diagrams show the main transitions with short labels; the transition table below is the complete description, with all conditions and actions.

**ST-01 Main states**

```mermaid
stateDiagram-v2
    [*] --> IDLE : start (key dialog)
    IDLE --> ZAPPING : key entered / service selected
    ZAPPING --> ZAPPING : new channel change
    ZAPPING --> PLAYING : first picture
    ZAPPING --> IDLE : start error / key_invalid
    PLAYING --> ZAPPING : channel change
    PLAYING --> IDLE : service removed / pipeline_error / buffer empty after reconnect_failed
    note right of PLAYING : substates ST-01a, reception ST-01b
    note left of IDLE : Ctrl+Q exits from every state (SC-17)
```

**ST-01a Substates of PLAYING**

```mermaid
stateDiagram-v2
    [*] --> LIVE
    LIVE --> PAUSED : P
    LIVE --> TIMESHIFT : R
    PAUSED --> TIMESHIFT : P
    PAUSED --> LIVE : L / F reaches live
    TIMESHIFT --> PAUSED : P
    TIMESHIFT --> LIVE : L / F reaches live / end reached
```

R and F while PAUSED move the paused position and keep PAUSED; R and F while TIMESHIFT keep TIMESHIFT. These transitions to the same state are listed only in the table.

**ST-01b Reception state (while PLAYING)**

```mermaid
stateDiagram-v2
    [*] --> RECEIVING
    RECEIVING --> RECONNECTING : 5 s without data / 2 failed keepalives
    RECONNECTING --> RECEIVING : restored
    RECONNECTING --> STOPPED : 3rd attempt failed
    STOPPED --> [*] : end of buffered content (PLAYING to IDLE)
```

RECEIVING, RECONNECTING and STOPPED are reception states inside PLAYING, not main states beside IDLE, ZAPPING and PLAYING. STOPPED lasts only while the buffered content is still played out (or paused); when its end is reached the main state changes from PLAYING to IDLE.

**Transition table.** The diagrams show the main transitions; this table is complete. A command that is not listed for the current state is answered with `invalid_state` and changes nothing.

| State | Event or command | Condition | Next state | Action |
|---|---|---|---|---|
| IDLE | `key.set` | form valid, service list available | ZAPPING | `set_seed`, start the first service |
| IDLE | `key.set` | form valid, no service list | IDLE | `set_seed`, "Loading services...", start when the list arrives |
| IDLE | `key.set` | form invalid | IDLE | `invalid_key_format` |
| IDLE | service list arrives | key entered, nothing started yet | ZAPPING | start the first service |
| IDLE | `service.*` | key `entered` or `valid` | ZAPPING | start the service |
| IDLE | `key.request` | key `none`, `entered` or `invalid` | IDLE | allow the key dialog |
| IDLE | `key.request` | key `valid` | IDLE | `invalid_state`, no message |
| ZAPPING | `service.digit` | — | ZAPPING | show the digits; the start continues |
| ZAPPING | `service.next`, `service.prev`, `service.select`, confirmed number | known service | ZAPPING | abort the start (`aborted`), start the new service |
| ZAPPING | `first-frame` | — | PLAYING / LIVE | `service.changed`, `completed` |
| ZAPPING | ECM authentication fails | — | IDLE | `reset`, TEARDOWN, `key_invalid`, dialog open |
| ZAPPING | phase fails or times out | — | IDLE | close everything opened, error code; key kept (`entered` if before the ECM) |
| PLAYING | `service.*` | — | ZAPPING | `close`, TEARDOWN, `clear_cw`, start the new service |
| PLAYING | playing service removed from the list | — | IDLE | close, `service_unavailable` |
| PLAYING | media pipeline fails | — | IDLE | close, `pipeline_error` |
| PLAYING (reception STOPPED) | end of buffered content reached | — | IDLE | close, `reconnect_failed` message |
| PLAYING | `key.request` | — | PLAYING | `invalid_state` (UI shows the notification) |
| LIVE | `playback.toggle-pause` | — | PAUSED | `pause` |
| LIVE | `timeshift.rewind` | — | TIMESHIFT | `seek` (combined) |
| LIVE | `timeshift.forward` | — | LIVE | none |
| PAUSED | `playback.toggle-pause` | — | TIMESHIFT | `resume` |
| PAUSED | `timeshift.rewind` / `timeshift.forward` | target before live | PAUSED | `seek` |
| PAUSED | `timeshift.forward` / `timeshift.live` | reaches live | LIVE | `go_live` |
| TIMESHIFT | `playback.toggle-pause` | — | PAUSED | `pause` |
| TIMESHIFT | `timeshift.rewind` / `timeshift.forward` | target before live | TIMESHIFT | `seek` |
| TIMESHIFT | `timeshift.forward` / `timeshift.live` / end of received content | reaches live | LIVE | `go_live` |
| RECEIVING | no data for 5 s / 2 failed keepalives | — | RECONNECTING | start restore attempts |
| RECONNECTING | attempt succeeds | — | RECEIVING | `mark_reconnect` |
| RECONNECTING | third attempt fails | — | STOPPED | `reconnect_failed`, 5 s notification while the buffer plays |
| STOPPED | end of buffered content reached (at once if live) | — | IDLE | close, message until the next user action |
| any | Ctrl+Q | — | end | SC-17 (a close request of the window is handled the same way) |

### ST-02 Phases of ZAPPING

```mermaid
stateDiagram-v2
    [*] --> CloseOld : channel change
    CloseOld --> Setup : rtsp_url valid
    CloseOld --> Failed : rtsp_url missing or invalid / service_unavailable
    Setup --> WaitFirstData : SETUP and PLAY 2xx (3 s each)
    Setup --> Failed : error or 3 s / rtsp_setup_failed
    WaitFirstData --> WaitPSI : first-data
    WaitFirstData --> Failed : 2 s / no_stream
    WaitPSI --> WaitECM : PAT and PMT valid
    WaitPSI --> Failed : 2 s / pat_pmt_timeout
    WaitPSI --> Failed : unexpected_pat, service_mismatch, unsupported_stream
    WaitECM --> WaitECM : malformed ECM discarded
    WaitECM --> StartPlayer : CA_OK
    WaitECM --> KeyInvalid : CA_INVALID_AUTH
    WaitECM --> Failed : 2 s after the PMT, not restarted by discarded ECMs / ecm_timeout
    StartPlayer --> WaitFirstFrame : descrambling-check ok
    StartPlayer --> Failed : check failed or 2 s / descrambling_failed
    StartPlayer --> Failed : media pipeline fails / pipeline_error
    WaitFirstFrame --> [*] : first-frame, to PLAYING
    Failed --> [*] : close, to IDLE with message
    KeyInvalid --> [*] : reset, to IDLE with key dialog
```

A new channel change in any phase abandons the phases (`aborted`) and starts again at `CloseOld` for the new service.

### ST-03 Key state

```mermaid
stateDiagram-v2
    [*] --> none : application start
    none --> none : key.set with invalid form
    none --> entered : key.set with valid form, user key derived
    entered --> verifying : a service start reaches the ECM
    verifying --> valid : process_ecm CA_OK
    verifying --> invalid : process_ecm CA_INVALID_AUTH (keys reset)
    verifying --> entered : start failed before the ECM was processed (e.g. ecm_timeout)
    invalid --> invalid : key.set with invalid form
    invalid --> entered : key.set with valid form
    entered --> entered : key.set with valid form (dialog opened with K)
    valid --> [*] : application exit (keys reset)
```

In `valid` the key is kept for the whole session, also after a service start error; K does not open the key dialog in `valid`, and key entry is not possible while a service is playing. In `entered` the key is kept but not yet verified; any service start verifies it.

## 2. Sequence diagrams

Messages are the operations and events of the APIs in `design/api/`. Solid arrows are calls or commands, dashed arrows are results and events, open arrows are network data.

Every participant is named after its layer and block, as `layer / block: module`:

| Prefix | Layer and block |
|---|---|
| `APP` | Applications |
| `AL / Runtime` | Middleware / AL, application runtime |
| `AL / DTV MW` | Middleware / AL, DTV Middleware |
| `AL / Media Player` | Middleware / AL, Media Player (custom) |
| `PAL / DTV SDK` | Platform / PAL / OS, DTV SDK |
| `PAL / A/V SDK` | Platform / PAL / OS, GStreamer behind the media pipeline adapter |
| `PAL` | Platform / PAL / OS, separate component (Software DEMUX, CA SDK) |
| `EXT` | Outside the receiver (simulated headend) |

| ID | Diagram | Scenario |
|---|---|---|
| SQ-01 | Start, service installation and key entry | SC-01, SC-14 |
| SQ-02 | Zapping: first service and channel change | SC-01, SC-03 |
| SQ-03 | Parsing of PAT, PMT and ECM | SC-03, SC-05 |
| SQ-04 | Wrong key and retry | SC-02 |
| SQ-05 | Timeshift: pause, jump and resume | SC-06, SC-07 |
| SQ-06 | Audio language change from the buffer | SC-09 |
| SQ-07 | Stream interruption and reconnect | SC-12, SC-13 |

The data flow (producer, buffer between producer and consumer, descrambling on read) is shown in the data path of `04-architecture.md`, section 3.1.

### SQ-01 Start, service installation and key entry (SC-01, SC-14)

```mermaid
sequenceDiagram
    actor User
    participant SH as AL / Runtime: Native Shell
    participant CFG as AL / DTV MW: Configuration loader
    participant API as AL / DTV MW: Web API server
    participant UI as APP: Web UI
    participant SEM as AL / DTV MW: Service and EPG manager
    participant REST as EXT: OTT MW REST server
    participant ZAP as AL / DTV MW: Zapper
    participant CAC as AL / DTV MW: CA control
    participant CA as PAL: CA SDK

    User->>SH: start application
    SH->>CFG: read and validate the configuration
    CFG->>CA: init(subscriber_id, salt, Argon2id parameters)
    CA-->>CFG: CA_OK
    SH->>API: start HTTP and WebSocket on 127.0.0.1, create token
    SH->>UI: load the Web UI URL with the token in the fragment
    UI->>API: WebSocket connect (Origin checked), session.auth(token)
    API-->>UI: completed
    UI->>API: state.get
    API-->>UI: completed (IDLE, key none, last_event_seq)
    UI->>UI: open the key dialog
    par service installation and EPG (worker threads)
        SEM->>REST: GET /services
        REST-->>SEM: 200, service list
        SEM->>SEM: install the services (service_id, number, name, rtsp_url)
        SEM-->>ZAP: service list available
        ZAP-->>API: service.list-changed
        SEM->>REST: GET /epg?date=today, GET /epg?date=tomorrow
        REST-->>SEM: 200, events
        SEM-->>ZAP: EPG available
    end
    User->>UI: type the key (masked), Enter
    UI->>API: key.set(key)
    UI->>UI: clear the field and its copy of the key
    API-->>UI: accepted
    API->>ZAP: key.set
    ZAP->>CAC: check the form
    CAC->>CA: set_seed(seed) on a worker thread
    CA-->>CAC: CA_OK (user key derived)
    CAC-->>ZAP: user key ready
    ZAP-->>API: completed, key.state-changed(entered)
    API-->>UI: completed, key.state-changed(entered)
    ZAP->>ZAP: start the first service of the list (SQ-02)
```

### SQ-02 Zapping: first service and channel change (SC-01, SC-03)

```mermaid
sequenceDiagram
    participant UI as APP: Web UI
    participant API as AL / DTV MW: Web API server
    participant ZAP as AL / DTV MW: Zapper
    participant RTSP as AL / DTV MW: RTSP client
    participant MP as AL / Media Player
    participant IN as PAL / DTV SDK: IP input
    participant DMX as PAL: Software DEMUX
    participant CAC as AL / DTV MW: CA control
    participant CA as PAL: CA SDK
    participant MPA as PAL / A/V SDK: Media pipeline
    participant HE as EXT: Streaming server

    UI->>API: service.next
    API-->>UI: accepted
    API->>ZAP: service.next
    opt a service is playing
        ZAP->>MP: close() (feeding stopped, buffer deleted)
        ZAP->>DMX: live_channel_close (all)
        ZAP->>IN: input_close
        ZAP->>RTSP: teardown
        ZAP->>CAC: clear the control word
        CAC->>CA: clear_cw()
    end
    ZAP-->>API: playback.state-changed(ZAPPING)
    ZAP->>RTSP: setup(rtsp_url)
    RTSP->>HE: SETUP (Transport client_port=P, X-Subscriber-Id)
    HE-->>RTSP: 200 OK, Session (within 3 s)
    ZAP->>IN: input_open(P)
    RTSP->>HE: PLAY
    HE-->>RTSP: 200 OK (within 3 s)
    HE-)IN: RTP with MPEG-TS
    IN->>DMX: live_push(packet groups)
    IN-->>ZAP: first-data (within 2 s)
    ZAP->>ZAP: PAT, PMT and ECM (SQ-03): PIDs, audio PID, control word ready
    Note over ZAP,DMX: Recording starts only now, after CA_OK (key verified)
    ZAP->>MP: open(service, video PID, audio PIDs, audio PID)
    MP->>MPA: create, set_volume, set_mute
    MP->>DMX: playback_select(video PID, audio PID)
    MP->>MPA: play
    ZAP->>DMX: live_record_open(on_group = Media Player append)
    DMX->>MP: append(packet group), scrambled, into the buffer
    MP->>CA: descramble(group) on read, feeding thread
    MP->>MP: descrambling check (00 00 01)
    MP-->>ZAP: descrambling-check(ok) (within 2 s)
    MP->>DMX: playback_push(clear TS)
    DMX->>MPA: push_video, push_audio (elementary streams)
    MPA-->>MP: first-frame
    MP-->>ZAP: first-frame, state-changed(LIVE), done(open)
    ZAP-->>API: playback.state-changed(PLAYING, LIVE), service.changed
    API-->>UI: events, completed
    UI->>UI: show the info banner for 5 s
```

### SQ-03 Parsing of PAT, PMT and ECM (SC-03, SC-05)

```mermaid
sequenceDiagram
    participant HE as EXT: Streaming server
    participant IN as PAL / DTV SDK: IP input
    participant DMX as PAL: Software DEMUX (section filters)
    participant ZAP as AL / DTV MW: Zapper
    participant PSI as AL / DTV MW: PSI parser
    participant CAC as AL / DTV MW: CA control
    participant CA as PAL: CA SDK
    participant API as AL / DTV MW: Web API server

    ZAP->>DMX: live_section_open(PID 0x0000, table 0x00)
    loop PAT, PMT and ECM repeated every 500 ms
        HE-)IN: RTP with MPEG-TS
        IN->>DMX: live_push(packet groups)
        DMX->>DMX: assemble section, check CRC32 and current_next_indicator
    end
    DMX-->>PSI: section (PAT)
    PSI->>PSI: exactly one program, program_number = service_id
    alt PAT invalid
        PSI-->>ZAP: unexpected_pat or service_mismatch (start failure)
    else PAT valid
        PSI-->>ZAP: PMT PID
    end
    ZAP->>DMX: live_section_open(PMT PID, table 0x02)
    DMX-->>PSI: section (PMT, within 2 s of the first data)
    PSI->>PSI: video 0x1B, audio 0x0F with ISO 639 language, CA descriptor 0xF123 with CA_PID, PCR_PID
    alt mandatory element missing
        PSI-->>ZAP: unsupported_stream (start failure)
    else PMT valid
        PSI-->>ZAP: video PID, audio PIDs and languages, CA_PID
    end
    ZAP->>ZAP: choose the audio PID (session preference or first audio)
    ZAP-->>API: audio.languages-changed
    ZAP->>CAC: obtain the control word (CA_PID)
    CAC->>DMX: live_section_open(CA_PID, table 0x80)
    ZAP-->>API: key.state-changed(verifying) if the key is not yet valid
    DMX-->>CAC: section (ECM, within 2 s of the PMT)
    CAC->>CA: process_ecm(ECM, service_id)
    alt CA_OK
        CA-->>CAC: CA_OK (control word cached in the CA SDK)
        CAC-->>ZAP: control word ready, key valid
    else CA_INVALID_DATA
        CA-->>CAC: CA_INVALID_DATA (malformed ECM)
        CAC->>CAC: discard, wait for the next repetition (ecm_timeout after 2 s)
    else CA_INVALID_AUTH
        CA-->>CAC: CA_INVALID_AUTH (GCM authentication failed)
        CAC-->>ZAP: key invalid (SQ-04)
    end
    Note over DMX,PSI: Later PMT repetitions are only checked by version_number, a change is logged
```

### SQ-04 Wrong key and retry (SC-02)

```mermaid
sequenceDiagram
    actor User
    participant UI as APP: Web UI
    participant API as AL / DTV MW: Web API server
    participant ZAP as AL / DTV MW: Zapper
    participant CAC as AL / DTV MW: CA control
    participant RTSP as AL / DTV MW: RTSP client
    participant DMX as PAL: Software DEMUX
    participant IN as PAL / DTV SDK: IP input
    participant CA as PAL: CA SDK

    Note over ZAP,CA: Service start as in SQ-02, ECM as in SQ-03
    CAC->>CA: process_ecm(ECM, service_id)
    CA-->>CAC: CA_INVALID_AUTH
    CAC->>CA: reset() (keys overwritten with zeros)
    CAC-->>ZAP: key invalid
    Note over ZAP,DMX: Record channel never opened, nothing recorded
    ZAP->>DMX: live_channel_close (all)
    ZAP->>IN: input_close
    ZAP->>RTSP: teardown
    ZAP-->>API: key.state-changed(invalid), playback.state-changed(IDLE)
    API-->>UI: events
    UI->>UI: empty field, "Invalid key. Please try again." in red
    User->>UI: type the correct key, Enter
    UI->>API: key.set(key)
    API-->>UI: accepted
    API->>ZAP: key.set
    ZAP->>CAC: check the form
    CAC->>CA: set_seed(seed)
    CA-->>CAC: CA_OK
    ZAP-->>API: completed, key.state-changed(entered)
    ZAP->>ZAP: start the same service again (SQ-02 from SETUP)
```

### SQ-05 Timeshift: pause, jump and resume (SC-06, SC-07)

```mermaid
sequenceDiagram
    actor User
    participant UI as APP: Web UI
    participant API as AL / DTV MW: Web API server
    participant ZAP as AL / DTV MW: Zapper
    participant MP as AL / Media Player
    participant DMX as PAL: Software DEMUX
    participant MPA as PAL / A/V SDK: Media pipeline

    User->>UI: P
    UI->>API: playback.toggle-pause
    API-->>UI: accepted
    API->>ZAP: playback.toggle-pause
    ZAP->>MP: pause()
    MP->>MPA: pause
    MPA-->>MP: state-changed(PAUSED)
    MP-->>ZAP: state-changed(PAUSED), position(offset), done(pause)
    ZAP-->>API: playback.state-changed(PAUSED), timeshift.position-changed
    API-->>UI: events, completed
    Note over DMX,MP: Reception continues, the record channel keeps appending to the buffer (d,m)
    loop every 1 s while paused
        MP-->>ZAP: position(offset)
        ZAP-->>UI: timeshift.position-changed (through the Web API)
    end
    loop each press of R within 400 ms of the previous one
        User->>UI: R
        UI->>API: timeshift.rewind
        API-->>UI: accepted
        API->>ZAP: timeshift.rewind
        ZAP->>ZAP: total -= 10 s, clamped to oldest and live, restart the 400 ms interval
    end
    Note over ZAP: 400 ms without a press
    ZAP->>MP: seek(total)
    MP->>MP: last random access point at or before the target
    MP->>DMX: playback_flush(all)
    MP->>MPA: flush(all)
    MPA-->>MP: flush-done
    MP->>DMX: playback_push from the new position until the first picture (preroll)
    MP-->>ZAP: position(offset), done(seek), substate stays PAUSED
    ZAP-->>API: timeshift.position-changed, completed for every press
    API-->>UI: events, completed
    User->>UI: P
    UI->>API: playback.toggle-pause
    API->>ZAP: playback.toggle-pause
    ZAP->>MP: resume()
    MP->>MPA: play
    MPA-->>MP: state-changed(PLAYING)
    MP-->>ZAP: state-changed(TIMESHIFT), position(offset), done(resume)
    ZAP-->>API: events, completed
```

### SQ-06 Audio language change from the buffer (SC-09)

```mermaid
sequenceDiagram
    actor User
    participant UI as APP: Web UI
    participant API as AL / DTV MW: Web API server
    participant ZAP as AL / DTV MW: Zapper
    participant MP as AL / Media Player
    participant DMX as PAL: Software DEMUX
    participant MPA as PAL / A/V SDK: Media pipeline

    User->>UI: A
    UI->>UI: show the language list from the model
    User->>UI: choose a language, Enter
    UI->>API: audio.select(audio_pid)
    API-->>UI: accepted
    API->>ZAP: audio.select
    ZAP->>ZAP: check the PID, store the language as session preference
    ZAP->>MP: select_audio(audio_pid)
    MP->>DMX: select_audio(audio_pid), playback_flush(audio)
    DMX->>DMX: audio PID channel switched to the new PID
    MP->>MPA: flush(audio)
    Note over DMX,MPA: Video continues, the buffer is unchanged (all audio PIDs are kept)
    MPA-->>MP: flush-done(audio)
    MP-->>ZAP: done(select_audio)
    ZAP-->>API: audio.language-changed
    API-->>UI: event, completed
```

### SQ-07 Stream interruption and reconnect (SC-12, SC-13)

```mermaid
sequenceDiagram
    participant UI as APP: Web UI
    participant ZAP as AL / DTV MW: Zapper
    participant RTSP as AL / DTV MW: RTSP client
    participant MP as AL / Media Player
    participant IN as PAL / DTV SDK: IP input
    participant DMX as PAL: Software DEMUX
    participant CAC as AL / DTV MW: CA control
    participant CA as PAL: CA SDK
    participant HE as EXT: Streaming server

    HE--xIN: RTP stops
    Note over ZAP,IN: No stream-activity for 5 s
    RTSP->>RTSP: RECEIVING to RECONNECTING
    RTSP-->>ZAP: stream interrupted
    ZAP-->>UI: reception.state-changed(RECONNECTING)
    Note over MP: The buffer is kept. Paused or behind live: playback from the buffer continues (m,d)
    MP-->>ZAP: end-of-buffer (live, or end of received content)
    ZAP-->>UI: reception.state-changed(show_reconnecting)
    UI->>UI: "Reconnecting..." with indicator
    loop attempt 1 to 3 (wait 1 s, 2 s, 4 s)
        RTSP->>HE: TEARDOWN (best effort)
        RTSP->>HE: SETUP, PLAY
        HE-)IN: RTP
        IN-->>ZAP: first-data
        ZAP->>ZAP: PAT and PMT with the same PIDs (SQ-03)
        ZAP->>CAC: check the ECM of the restored stream
        CAC->>CA: process_ecm(ECM, service_id)
        CA-->>CAC: CA_OK (same control word), not CA_CW_CHANGED
        CAC-->>ZAP: control word unchanged
    end
    alt restore succeeded
        ZAP->>MP: mark_reconnect()
        DMX->>MP: append(packet group) into the same buffer
        RTSP->>RTSP: RECONNECTING to RECEIVING
        ZAP-->>UI: reception.state-changed(RECEIVING)
        UI->>UI: hide the message, no info banner
        Note over MP,DMX: At the reconnect marker the DEMUX playback input and the pipeline are flushed once
    else all attempts failed
        RTSP->>RTSP: RECONNECTING to STOPPED
        ZAP-->>UI: reception.state-changed(STOPPED), error(reconnect_failed)
        UI->>UI: "Failed to reconnect. Please try again later." for 5 s
        Note over MP: Playback continues while buffered content remains (paused may stay paused)
        MP-->>ZAP: end-of-buffer
        ZAP->>MP: close()
        ZAP->>ZAP: PLAYING to IDLE
        ZAP-->>UI: playback.state-changed(IDLE)
        UI->>UI: message until the next user action
    end
```
