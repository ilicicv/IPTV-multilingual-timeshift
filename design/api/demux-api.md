# ARCH-29 DEMUX API

## 1. Purpose and parties

The software DEMUX (ARCH-13) is the one demultiplexer of the receiver. It is a separate component in Platform / PAL / OS: the software replacement of the hardware DEMUX block, in the same way as the CA SDK replaces a hardware descrambler. It has two inputs and routes every PID to where it is needed.

| Party | Role |
|---|---|
| IP input (ARCH-12, DTV SDK) | Feeds the **live input** with TS packet groups. |
| DTV Middleware (ARCH-05, ARCH-07, ARCH-08) | Opens the live PID channels and section filters; receives sections. |
| Media Player (ARCH-10) | Receives the record channel (`append`); feeds the **playback input** with descrambled TS; selects the playback PIDs. |
| Media pipeline adapter (ARCH-14, DTV SDK) | Receives the elementary streams of the playback input. |

```mermaid
flowchart LR
    IN["IP input"] -- "live input (d)" --> LIVE["Live parser"]
    LIVE -- "record channel: all packets" --> BUF[("Timeshift buffer")]
    LIVE -- "section filters: PAT, PMT, ECM" --> MW["DTV Middleware"]
    MP["Media Player (feeding thread)"] -- "playback input (m), descrambled TS" --> PLAY["Playback parser"]
    PLAY -- "video PID channel: H.264 ES + PTS/DTS" --> VD["SW video decoder"]
    PLAY -- "audio PID channel: AAC ES + PTS" --> AD["SW audio decoder"]
```

The diagram uses the signal-path objects of a DTV SDK: the inputs correspond to input bands, the parsers to parser bands, the channels to PID channels.

## 2. Binding

- In-process function calls.
- Live input: called on the **receive thread**; the record channel callback is also called on the receive thread and must not block; sections are posted to the control thread through a bounded queue (16 sections, the newest is dropped when full).
- Playback input: called on the **feeding thread** of the Media Player; the elementary streams are handed to the media pipeline adapter on the same thread.
- Channel set-up (`live_*`, `playback_select`, `select_audio`) is called on the **control thread**.

## 3. Operations

### 3.1 Live input

| Operation | Parameters | Result | Thread |
|---|---|---|---|
| `live_push` | TS packet group, arrival time, discontinuity flag | none | receive |
| `live_record_open` | `on_group` callback (the `append` operation of the Media Player) | channel ID | control |
| `live_section_open` | `pid`, `table_id` | channel ID | control |
| `live_channel_close` | channel ID | `ok` | control |

| Function | Behaviour |
|---|---|
| Record channel | Passes every packet group, still scrambled, with arrival time and discontinuity flag to `on_group`. |
| Section filter | Collects the packets of its PID, assembles the section with `pointer_field` and `section_length`, checks the CRC32, `current_next_indicator` = 1, `section_number` = `last_section_number` = 0 and the `table_id`, and posts the complete section. Invalid or incomplete sections are discarded. |

Standard live channels:

| Channel | PID | `table_id` | Opened |
|---|---|---|---|
| PAT section filter | 0x0000 | 0x00 | after `input_open` of the IP input |
| PMT section filter | PMT PID from the PAT | 0x02 | after the PAT |
| ECM section filter | CA_PID from the PMT | 0x80 | after the PMT |
| Record channel | all PIDs | — | after the key has been verified |

### 3.2 Playback input

| Operation | Parameters | Result | Thread |
|---|---|---|---|
| `playback_select` | `video_pid`, `audio_pid` | `ok`, `invalid_argument` | control |
| `select_audio` | `audio_pid` | `ok`, `invalid_argument` | control |
| `playback_push` | descrambled TS packets, `discont` flag | `ok` | feeding |
| `playback_flush` | `which`: `all` or `audio` | `ok` | feeding or control |

| Function | Behaviour |
|---|---|
| PID channels | Only the selected video PID and the selected audio PID are passed on; all other packets of the playback input are dropped. |
| PES assembly | Assembles PES packets with `payload_unit_start_indicator` and the PES header; takes PTS (and DTS for video) and passes the elementary stream payload (H.264 access units, AAC ADTS frames) to the media pipeline adapter with `push_video` or `push_audio`. |
| Timestamps | PTS and DTS (90 kHz) are converted to nanoseconds relative to **one common base for both streams**: the first PTS or DTS of either stream after the last `playback_flush(all)`. `playback_flush(audio)` keeps the common base. A PTS wrap-around (2^33) is unwrapped. Video and audio share the PCR time base in the TS, so a common base keeps them in sync; a separate base per stream would shift them against each other and can stall the pipeline. |
| Discontinuity | A `playback_push` with `discont` (lost packets) drops the incomplete PES and marks the next elementary stream buffer of each stream with DISCONT; no flush. |
| `select_audio` | Switches the audio PID channel to the new PID; the incomplete PES of the old PID is dropped; the Media Player then flushes the audio branch of the media pipeline. The video channel is not touched. |
| `playback_flush` | Drops all incomplete PES (`all`) or only the audio one (`audio`); `all` also restarts the common timestamp base. Used after a jump, go live or a reconnect marker (`all`) and after an audio change (`audio`). |

## 4. Events

| Event | When | Content |
|---|---|---|
| `section` | A complete valid section is available (live input). | channel ID, `pid`, `table_id`, section bytes |

## 5. Ordering rules

1. The live section filters are opened in the order PAT, PMT, ECM; the record channel only after the key has been verified and the Media Player has been opened.
2. `playback_select` is called by the Media Player during `open`, before the first `playback_push`.
3. After every `playback_flush` the media pipeline is flushed in the same scope (`all` or `audio`) before new data is pushed.
4. On a channel change all live channels are closed, the playback input is flushed and its selection cleared.

## 6. Result codes

| Code | Meaning |
|---|---|
| `ok` | Done. |
| `invalid_argument` | Unknown PID. |
