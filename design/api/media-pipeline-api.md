# ARCH-23 Media pipeline API

## 1. Purpose and parties

This API hides GStreamer behind a small interface of the DTV SDK. GStreamer is used only as the A/V SDK: parsing of the elementary streams, software decoding, volume and output. It receives elementary streams from the software DEMUX; it does not demultiplex.

| Party | Role |
|---|---|
| Media Player (ARCH-10) | Creates and controls the pipeline. |
| Software DEMUX (ARCH-13) | Pushes the video and audio elementary streams with timestamps (on the feeding thread). |
| Media pipeline adapter (ARCH-14, DTV SDK) | Builds and runs the GStreamer pipeline. |
| GStreamer (A/V SDK) | Used by the adapter only. |

## 2. Binding

- In-process function calls.
- Control operations are called on the **control thread**; `push_video` and `push_audio` are called by the DEMUX on the **feeding thread** of the Media Player. The adapter is safe for these callers at the same time.
- `need-data` and `enough-data` are callbacks on a GStreamer streaming thread. They only signal the feeding thread; they never block, never read the buffer, never descramble and never demultiplex.
- All other notifications are delivered as events into the message queue of the control thread.
- The adapter keeps no state between pipelines (volume and mute are set again by the Media Player after every `create`).

## 3. Pipeline structure

| Branch | Function (GStreamer elements are implementation-dependent; examples in brackets) |
|---|---|
| Video | Application source for the H.264 elementary stream (`appsrc`) → H.264 parser (`h264parse`) → **SW video decoder** (software H.264 decoder) → video sink drawn in the lower (video) layer of the Native Shell window. |
| Audio | Application source for the AAC elementary stream (`appsrc`) → AAC parser (`aacparse`) → **SW audio decoder** (software AAC decoder) → conversion → `volume` → audio sink. |
| Synchronisation | Both branches run on the pipeline clock; audio and video are synchronised by the buffer timestamps set by the DEMUX. |
| Queue limits | Both `appsrc` queues are limited **by time, with the same limit** (e.g. `max-time` 1 s), not by bytes. With byte limits the two queues hold very different durations (video has a much higher bitrate), so the feeding thread may stop on a full video queue while little audio is queued. A feasibility test with 200 kB byte limits did not stall, but time limits make the behaviour independent of the bitrates. |

## 4. Operations

| Operation | Parameters | Result | Completion | Thread |
|---|---|---|---|---|
| `create` | `video_target` (video layer of the Shell window) | `ok`, `pipeline_error` | synchronous; the pipeline is ready but not playing | control |
| `play` | — | `ok`, `pipeline_error` | event `state-changed(PLAYING)` | control |
| `pause` | — | `ok`, `pipeline_error` | event `state-changed(PAUSED)` | control |
| `flush` | `which`: `all` or `audio` | `ok` | event `flush-done`; queued data of both branches (`all`, flush-start and flush-stop with reset of the running time) or only of the audio branch (`audio`) is discarded; the playing or paused state is kept; in the paused state the pipeline prerolls and shows the first picture of the data pushed after the flush | control |
| `set_volume` | `value`: 0.0 to 1.0 | `ok`, `invalid_argument` | synchronous | control |
| `set_mute` | `on`: true or false | `ok` | synchronous | control |
| `push_video` | H.264 access unit, PTS, DTS (nanoseconds), `discont` flag | `ok`, `flushing` | synchronous; never blocks longer than one buffer copy | feeding |
| `push_audio` | AAC frame, PTS (nanoseconds), `discont` flag | `ok`, `flushing` | synchronous | feeding |
| `destroy` | — | `ok` | synchronous; stops and releases the pipeline | control |

## 5. Callbacks and events

| Name | Kind | When | Content |
|---|---|---|---|
| `need-data` | callback (GStreamer thread) | A source wants more data. | `which`: `video` or `audio` |
| `enough-data` | callback (GStreamer thread) | A source queue is full; the feeding thread stops while either source is full, because the DEMUX feeds both from the same TS. | `which` |
| `state-changed` | event | The pipeline has reached a new state. | `state`: `PLAYING`, `PAUSED` |
| `first-frame` | event | The first video frame after `create` has been rendered. | — |
| `flush-done` | event | A `flush` has finished. | `which` |
| `underrun` | event | The pipeline ran out of data while playing (e.g. during a stream interruption). | — |
| `error` | event | A GStreamer error. | `detail` (for the log) |

## 6. Ordering rules

1. After `create` and before `play` the Media Player calls `set_volume` and `set_mute`, and selects the PIDs in the DEMUX (`playback_select`).
2. A push with the `discont` flag marks a gap (lost packets); the pipeline continues without a flush.
3. A jump, go live or reconnect marker: `playback_flush(all)` in the DEMUX and `flush(all)` here, then pushes from the new position.
4. An audio change: `select_audio` and `playback_flush(audio)` in the DEMUX and `flush(audio)` here; the video branch continues.
5. `destroy` is called only after the feeding thread of the Media Player has stopped.

## 7. Result codes

| Code | Meaning |
|---|---|
| `ok` | Done or accepted. |
| `invalid_argument` | Value out of range. |
| `flushing` | Data dropped during a flush. |
| `pipeline_error` | The pipeline could not be created or changed state. |
