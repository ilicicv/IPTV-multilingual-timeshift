# ARCH-25 Media Player API

## 1. Purpose and parties

This API defines how the DTV Middleware controls the custom Media Player and what the Media Player reports back.

| Party | Role |
|---|---|
| DTV Middleware (ARCH-05 Zapper and state machine) | Caller. Decides whether a command is allowed, which service and audio PID are played, and the total offset of a jump. |
| Software DEMUX (ARCH-13) | Its live record channel appends the received packet groups to the timeshift buffer of the Media Player; its playback input receives the descrambled TS from the feeding thread and passes the elementary streams to the media pipeline. |
| Media Player (ARCH-10) with the timeshift buffer and index (ARCH-11) | Callee. Executes playback: buffer, position, substates LIVE / PAUSED / TIMESHIFT, feeding of the DEMUX playback input, volume and mute. |

The Media Player uses the DEMUX API (ARCH-29, playback input), the media pipeline API (ARCH-23) and the `descramble` operation of the CA SDK API (ARCH-24).

## 2. Binding

- In-process function calls.
- Operations are called on the **control thread**, except `append`, which is called on the **receive thread** by the record channel.
- Operations return at once with a result code. An operation marked *asynchronous* finishes later with exactly one `done` event; the DTV Middleware sends the `completed` message to the UI only after this event.
- Events are delivered as messages into the queue of the control thread; they are never delivered as direct calls into the DTV Middleware.
- The Media Player owns one internal thread, the **feeding thread**, which reads from the buffer, descrambles and pushes the data into the playback input of the DEMUX, which hands the elementary streams to the media pipeline, only while the pipeline requests data.

## 3. Operations

| Operation | Parameters | Result | Asynchronous | Allowed when | Thread |
|---|---|---|---|---|---|
| `open` | `service_id`; `video_pid`; `audio_pids` (all audio PIDs of the service); `audio_pid` (initially selected) | `ok`, `invalid_argument`, `pipeline_error` | yes, `done(open)` after the first picture | closed | control |
| `append` | packet group: whole TS packets as received, arrival time (monotonic clock), discontinuity flag | none | no | open | receive |
| `mark_reconnect` | — | `ok` | no | open | control |
| `pause` | — | `ok`, `invalid_state` | yes, `done(pause)` after the pipeline is paused | LIVE, TIMESHIFT | control |
| `resume` | — | `ok`, `invalid_state` | yes, `done(resume)` after the pipeline plays | PAUSED | control |
| `seek` | `offset_s`: signed total offset in seconds from the current position (negative = back) | `ok`, `invalid_state` | yes, `done(seek)` after the flush and restart | LIVE, PAUSED, TIMESHIFT | control |
| `go_live` | — | `ok`, `invalid_state` | yes, `done(go_live)` | PAUSED, TIMESHIFT | control |
| `select_audio` | `audio_pid` (one of `audio_pids` of `open`) | `ok`, `invalid_argument`, `invalid_state` | yes, `done(select_audio)` after the audio branch is switched | LIVE, PAUSED, TIMESHIFT | control |
| `set_volume` | `level`: 0 to 100 in steps of 5 | `ok`, `invalid_argument` | no | always | control |
| `set_mute` | `on`: true or false | `ok` | no | always | control |
| `get_state` | — | substate, offset from live in seconds, oldest and newest buffer time, volume level, mute state | no | always | control |
| `close` | — | `ok` | no (returns after the feeding thread has stopped) | open | control |

### 3.1 Behaviour of the operations

| Operation | Behaviour |
|---|---|
| `open` | Creates an empty buffer and a media pipeline (`create`), sets the volume and the mute state, selects the video PID and the initial audio PID in the playback input of the DEMUX (`playback_select`), starts the pipeline and the feeding thread. Feeding starts at the first random access point that arrives (the live edge). On the first video TS packet with `payload_unit_start_indicator` = 1 it performs the **descrambling check** (the descrambled payload must start with 00 00 01) and reports `descrambling-check`. When the pipeline reports the first picture, the substate becomes LIVE and `done(open)` is sent. |
| `append` | Appends the packet group to the buffer under the buffer lock. Records the arrival time and every packet with `random_access_indicator` = 1 in the index; a group with the discontinuity flag gets a **loss marker** before its first packet. When the buffer exceeds 30 minutes or 2.4 GB, the oldest data is dropped. Never blocks for longer than one group copy. |
| `mark_reconnect` | Writes a **reconnect marker** into the index at the current end of the buffer. |
| `pause` | Pauses the media pipeline; feeding stops because the pipeline no longer requests data. Substate PAUSED. Reception and `append` continue. |
| `resume` | Sets the pipeline to playing from the paused position. Substate TIMESHIFT. |
| `seek` | Target = position + `offset_s`. If the target is before the oldest kept moment, the oldest random access point is used. If the target reaches the newest data, the result is the same as `go_live`, also when paused. Otherwise playback position = last random access point at or before the target; the DEMUX playback input and the pipeline are flushed once (`all`) and feeding restarts there. Substate: from LIVE to TIMESHIFT; TIMESHIFT stays TIMESHIFT; PAUSED stays PAUSED (the paused position moves). When paused, the pipeline prerolls after the flush: the feeding thread supplies data until the first picture at the new position is shown, then feeding stops and playback stays paused. |
| `go_live` | Position = last random access point before the end of the buffer; DEMUX playback input and pipeline flushed (`all`); the pipeline plays; substate LIVE. |
| `select_audio` | Calls `select_audio` and `playback_flush(audio)` of the DEMUX and `flush(audio)` of the media pipeline: the audio PID channel switches to the new PID and only the audio branch is flushed; the video continues. The buffer is not changed. |
| `set_volume`, `set_mute` | Stores the value for the session and applies it to the current pipeline (`level / 100`, mute on or off). Mute does not change the stored level. The stored values are applied to every new pipeline created by `open`. |
| `close` | Stops and joins the feeding thread, destroys the pipeline and deletes the buffer. The volume and mute state are kept. |

### 3.2 Rules applied by the feeding thread

| Situation | Behaviour |
|---|---|
| Pipeline sends need-data | Read the next packet group at the position (copy under the lock), descramble it outside the lock, push it into the playback input of the DEMUX (`playback_push`). |
| Pipeline sends enough-data | Stop reading until the next need-data. The video and the audio source signal separately; reading continues only while neither source has signalled enough-data, because one pushed TS group feeds both. |
| Paused after a jump | Supply data only until the pipeline has shown the first picture at the new position (preroll). |
| Loss marker reached | Push the next data into the DEMUX with the `discont` flag; no flush. |
| Reconnect marker reached | Flush the DEMUX playback input and the pipeline once (`all`), then continue with the data after the marker. |
| Position overwritten (older than the oldest kept data) | Move to the oldest random access point, keep the substate (paused stays paused), send `position`. No message to the user. |
| End of the received content reached | During reception: the substate becomes LIVE. While no data arrives (stream interruption): send `end-of-buffer`, set the substate to LIVE (position at the end of the buffer, the last picture stays on screen) and wait for new data; if reception becomes STOPPED, the DTV Middleware closes the Media Player. |

## 4. Events

| Event | When | Content |
|---|---|---|
| `done` | An asynchronous operation has finished. | `op` (operation name), `result` (`ok`, `pipeline_error`) |
| `descrambling-check` | The first video packet with `payload_unit_start_indicator` = 1 has been checked after `open`. | `result`: `ok` or `failed` |
| `first-frame` | The media pipeline has shown the first picture after `open`. | — |
| `state-changed` | The substate has changed. | `substate`: `LIVE`, `PAUSED`, `TIMESHIFT` |
| `position` | After every `pause`, `resume`, `seek` and `go_live`; every 1 s while PAUSED; when the position is moved because it was overwritten. | `offset_s`: offset from live in seconds (difference of the arrival times of the end of the buffer and of the position) |
| `end-of-buffer` | Playback has reached the end of the received content while no data arrives. | — |
| `error` | The media pipeline reports an error. | `code`: `pipeline_error`, detail for the log. The DTV Middleware treats it as a start failure during ZAPPING; during playback it stops playback and goes to IDLE with `pipeline_error`. |

## 5. Ordering and timing rules

1. `open` is called only after the control word of the service is available in the CA SDK; the DTV Middleware connects the record channel to `append` right after `open` returns `ok`.
2. The 2 s limit of the descrambling check is measured by the DTV Middleware from the moment the key is verified; the Media Player only reports the result.
3. `close` returns only after the feeding thread has stopped; the DTV Middleware calls `clear_cw` of the CA SDK only after `close` has returned. This keeps the control word from being changed while it is in use.
4. The DTV Middleware sends at most one asynchronous operation at a time and waits for its `done` before the next one; quick R/F presses are added up by the DTV Middleware into one `seek`.
5. `set_volume`, `set_mute` and `get_state` may be called at any time, also while an asynchronous operation is in progress.
6. Callbacks of the media pipeline (need-data, enough-data, pipeline events) never read the buffer, never descramble and never call the DTV Middleware directly; they only signal the feeding thread or post a message.
7. During a reconnect the Media Player is not closed: its buffer and substate are kept, and the DTV Middleware calls `mark_reconnect` before the first packet group of the restored stream.

## 6. Result and error codes

| Code | Meaning |
|---|---|
| `ok` | The operation was accepted (synchronous operations: done). |
| `invalid_state` | The operation is not allowed in the current substate. The DTV Middleware checks the state first, so this code indicates a defect. |
| `invalid_argument` | A parameter is out of range (e.g. an audio PID that is not in `audio_pids`, a volume level that is not 0 to 100 in steps of 5). |
| `pipeline_error` | The media pipeline could not be created or failed. |

## 7. Example call orders

**Start of a service** (after the CW is available):

1. DTV Middleware: `open(service_id, video_pid, audio_pids, audio_pid)` → `ok`
2. DTV Middleware connects the record channel; receive thread: `append(group)` repeatedly
3. Media Player → `descrambling-check(ok)`
4. Media Player → `first-frame`, `state-changed(LIVE)`, `done(open, ok)`

**Three presses of R while live:**

1. UI → DTV Middleware: three `timeshift` commands within the debounce interval
2. DTV Middleware: `seek(-30)` → `ok`
3. Media Player: flush, restart at the random access point at or before -30 s → `state-changed(TIMESHIFT)`, `position(30)`, `done(seek, ok)`
4. DTV Middleware → UI: `completed` for all three commands

**Channel change:**

1. DTV Middleware: `close()` → `ok` (feeding stopped, buffer deleted)
2. DTV Middleware → CA SDK: `clear_cw()`
3. Start of the new service as above.

## 8. Test build

Only in the test build: the Media Player writes one log record per second, `BUFFER oldest=<s> newest=<s> substate=<substate>` (arrival times in monotonic seconds; substate LIVE, PAUSED or TIMESHIFT), and, when `test.buffer_dump_path` is configured, the start of the buffer to that file (test T-83).
