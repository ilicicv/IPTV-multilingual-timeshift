# Decisions

Project: Broadband Managed IPTV receiver, multilingual protected timeshift.


## 1. Confirmed decisions

| ID | Decision | Rationale | Affects |
|---|---|---|---|
| D-01 | Environment: Linux + Web (native service + web UI). | Course variant; UI in browser, TS handling native. |  |
| D-02 | Scrambling is TS-level. PAT/PMT are not scrambled. | As in DVB, PSI is readable without a key. |  |
| D-03 | Timeshift buffer: 30 min, whole TS packets, still scrambled. | Content stays protected until played. |  |
| D-04 | Changing the stream deletes the timeshift buffer. | Old content belongs to another service. |  |
| D-05 | Oldest data overwritten while watching: continue from the oldest available. | Avoids a playback error on overwrite. |  |
| D-06 | Commands are asynchronous: "accepted" and "completed". | Acceptance and completion are separate; UI never blocks. |  |
| D-07 | A stream carries a single service, not a whole multiplex. | Simpler parser; channel change = new stream. |  |
| D-08 | Zapper: CH+/- (wrap-around), number + ENTER or ~2 s pause; unknown number: stay, no message. | Required by the task; simple UI. |  |
| D-09 | User enters the key; wrong key gives `key_invalid`; buffer records only after a correct key. | Required by the task; no unreadable content in buffer. |  |
| D-10 | Buffer keeps all audio PIDs; language change applies from new segments. | Language change from the buffer without re-recording. |  |
| D-11 | Descrambling is done by the native service (PAL), not the browser. | Receiver function before DEMUX; browser must not hold the key. |  |
| D-12 | Services and EPG from OTT MW REST; PAT/PMT parsed from the TS. | Required by the task. |  |
| D-13 | Headend is assumed, outside the system; only its interface is defined. | Spec-only project; receiver needs just the interface. |  |
| D-14 | The key follows the full CAS chain (details TBD, see section 2). | Standard CAS model: user key, service key, control word. |  |

## 2. TBD (to define later)

- **Headend contract**: stream request (client → headend), RTP/TS stream format, REST endpoints (services, EPG), payload scrambling algorithm and the role of the key.
- **Video delivery to the web UI** (proposal, not final): `<video>` + local HLS (fMP4) + WebSocket control, in one window.
- Web UI pattern (MVP) and details of the control channel.
- Block-to-layer mapping (the architecture drafts in the docx are obsolete).
- CAS chain details (CAT/EMM/ECM, service key, control word) and how `key_invalid` is detected.
- Scrambling algorithm.
- Behaviour when PAT has more than one program (`unexpected_pat` or take the first).
- Playback states (LIVE, PAUSED, TIMESHIFT), controls and offset display.
- Info banner (basic and extended), subtitles (off by default).
- EPG (scope, refresh), stream request flow, RTSP out of scope.
- Gaps vs. the task: volume/mute, service list, EPG/TV guide UI, key map, timeouts.
- Browser choice and early H.264/AAC playback check.
- Separation of mandatory functionality from extensions; test specification.
