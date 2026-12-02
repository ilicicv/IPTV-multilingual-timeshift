# ARCH-19 WebSocket API

## 1. Purpose and parties

The only interface between the Web UI and the receiver logic.

| Party | Role |
|---|---|
| Web UI (ARCH-01), WebSocket client | Sends commands for user actions and shows the state it receives. |
| DTV Middleware, Web API server (ARCH-03) | Accepts, executes and completes commands, sends events. Decides whether a command is allowed. |
| Native Shell (ARCH-02) | Hands over the session token. |

## 2. Binding

| Item | Value |
|---|---|
| HTTP server | `http://127.0.0.1:<port>/` serves the Web UI files; `<port>` comes from the configuration. |
| WebSocket | `ws://127.0.0.1:<port>/ws`, listening on 127.0.0.1 only. |
| Session token | 128-bit random value created by the DTV Middleware at start, written as 32 hexadecimal characters. The Native Shell loads the UI as `http://127.0.0.1:<port>/#token=<token>`; the fragment is not sent to the server, the Web UI reads it. |
| Authorisation | The WebSocket handshake must carry `Origin: http://127.0.0.1:<port>`; the first message must be `session.auth` with the token. Otherwise the connection is closed. |
| Connections | One at a time; a new authorised connection replaces the old one. |
| Reconnection | On a lost connection the Web UI reconnects every 1 s with the same token and sends `state.get` after `session.auth`. Playback does not depend on the connection. |
| Encoding | UTF-8 JSON, one message per WebSocket text frame. |

## 3. Message format

Every message has `id`, `type` and `payload`.

| Message | Direction | `id` | `type` | `payload` |
|---|---|---|---|---|
| Command | UI → middleware | unique string chosen by the UI | command name | command parameters |
| Accepted | middleware → UI | `id` of the command | `accepted` | `{}` |
| Completed | middleware → UI | `id` of the command | `completed` | `success`; on success the result; on failure `error_code`, and for `invalid_state` also `command` and `state` |
| Event | middleware → UI | `e-<n>`, where n is the event sequence number, counted over the whole process | event name | event data |

Rules:

1. An allowed command gets `accepted` at once and `completed` later, with the same `id`.
2. A command that is not allowed in the current state gets only `completed` with `success: false` and `error_code: "invalid_state"`; the state does not change.
3. The middleware sends codes only, never message texts; the Web UI takes the text from the message catalog.
5. The payload of `key.set` is never written to a log by any party; logs show `"key": "***"`. The Web UI clears the input field and its copy of the key right after sending `key.set`.
4. The `state.get` snapshot carries everything the screen shows, including `error_code` (the error message still on screen, null if none; cleared by the next command that starts an action), `show_reconnecting` and `number_entry` (digits being typed), and `last_event_seq`; the first event delivered after it is `e-<last_event_seq + 1>`, with no gaps after that. No event older than the snapshot is delivered.

## 4. Commands

Only keys that request a receiver action send a command. Exit (Ctrl+Q) is not a command: the Native Shell handles it. Moving inside an open panel (channel list, TV guide, language list), opening and closing panels and showing the info banner are handled by the Web UI alone.

| Command | Key | Payload | `completed` when | Failure codes |
|---|---|---|---|---|
| `session.auth` | — | `token` | at once | `unauthorized` |
| `state.get` | — | — | at once, with the snapshot (section 6) | — |
| `key.request` | K | — | at once; success means the key dialog may open (only in IDLE with key state `none`, `entered` or `invalid`) | `invalid_state` (in PLAYING the UI shows "Key entry is not available during playback."; otherwise no message) |
| `key.set` | Enter in the key dialog | `key` | after the user key has been derived; the verification result follows as `key.state-changed` | `invalid_key_format`, `internal_error`, `invalid_state` |
| `service.select` | Enter in the channel list or TV guide | `service_id` | after the first picture of the service, or on failure | start error codes, `aborted`, `invalid_state` |
| `service.next` | Right arrow | — | as `service.select` | as `service.select` |
| `service.prev` | Left arrow | — | as `service.select` | as `service.select` |
| `service.digit` | 0-9 | `digit` | at once; allowed also in ZAPPING without aborting the start in progress; after 2 s without a key the number is started by the middleware and reported only by events | `invalid_state` |
| `service.number-confirm` | Enter while a number is being entered | — | as `service.select`; an unknown number completes with success and no change | as `service.select` |
| `playback.toggle-pause` | P | — | after the pipeline is paused or playing | `invalid_state` |
| `timeshift.rewind` | R | — | after the combined jump has been executed | `invalid_state` |
| `timeshift.forward` | F | — | after the combined jump; in LIVE at once with no change | `invalid_state` |
| `timeshift.live` | L | — | after playback is live | `invalid_state` |
| `audio.select` | Enter in the language list | `audio_pid` | after the audio is switched | `invalid_argument`, `invalid_state` |
| `volume.up` | Up arrow | — | at once | — |
| `volume.down` | Down arrow | — | at once | — |
| `volume.toggle-mute` | M | — | at once | — |
| `epg.get` | G | — | at once, with the EPG data of the current day | — |

## 5. Events

| Event | When | Payload |
|---|---|---|
| `playback.state-changed` | The receiver state or PLAYING substate changes. | `state`: `IDLE`, `ZAPPING`, `PLAYING`; `substate`: `LIVE`, `PAUSED`, `TIMESHIFT` or null |
| `service.changed` | A new service is playing (first picture). | `service_id`, `number`, `name`, `current_event`, `next_event` (null when unknown) |
| `service.events-changed` | The current event of the playing service ends, or new EPG data changes its current or next event. | `service_id`, `current_event`, `next_event` (null when unknown) |
| `service.list-changed` | A new service list is valid. | `services`: array of `service_id`, `number`, `name` |
| `service.number-entry` | A digit was typed or the entry ended. | `digits` (empty when the entry ended) |
| `timeshift.position-changed` | After a pause, resume, jump or go live, and every 1 s while paused. | `offset_s` |
| `audio.languages-changed` | The PMT of a new service is known. | `languages`: array of `audio_pid`, `language` (ISO 639 code, `und` when untagged) |
| `audio.language-changed` | The selected audio has changed. | `audio_pid`, `language` |
| `volume.changed` | Volume or mute changed. | `level` (0-100), `muted` |
| `key.state-changed` | The key state changed. | `state`: `none`, `entered`, `verifying`, `valid`, `invalid` |
| `reception.state-changed` | Reception state changed, and when the user reaches the end of the buffered content during an interruption. | `state`: `RECEIVING`, `RECONNECTING`, `STOPPED`; `show_reconnecting`: true when the "Reconnecting..." message is to be shown |
| `epg.changed` | New EPG data is available. | `date` |
| `service.list-status` | The service list is loading or unavailable. | `status`: `loading` while the first download is in progress (until its response or its time limit), `unavailable` after a failed or empty download while no list exists (also during the retries), `available` as soon as a list with at least one service is valid |
| `error` | A failure during operation (not the answer to a command). | `error_code` |

## 6. State snapshot (`state.get`)

```json
{
  "id": "c-1",
  "type": "completed",
  "payload": {
    "success": true,
    "state": "PLAYING",
    "substate": "TIMESHIFT",
    "reception": "RECEIVING",
    "key": "valid",
    "service": { "service_id": 101, "number": 1, "name": "News One",
                 "current_event": { "title": "Evening News", "start": "2026-12-01T19:00:00+01:00", "duration_s": 1800 },
                 "next_event": null },
    "services": [ { "service_id": 101, "number": 1, "name": "News One" } ],
    "service_list": "available",
    "languages": [ { "audio_pid": 257, "language": "eng" }, { "audio_pid": 258, "language": "srp" } ],
    "audio_pid": 258,
    "offset_s": 40,
    "last_event_seq": 310,
    "volume": { "level": 20, "muted": false },
    "error_code": null,
    "show_reconnecting": false,
    "number_entry": ""
  }
}
```

## 7. Examples

Jump back while live:

```json
{ "id": "c-17", "type": "timeshift.rewind", "payload": {} }
{ "id": "c-17", "type": "accepted", "payload": {} }
{ "id": "e-311", "type": "playback.state-changed", "payload": { "state": "PLAYING", "substate": "TIMESHIFT" } }
{ "id": "e-312", "type": "timeshift.position-changed", "payload": { "offset_s": 10 } }
{ "id": "c-17", "type": "completed", "payload": { "success": true } }
```

Rejected command:

```json
{ "id": "c-18", "type": "playback.toggle-pause", "payload": {} }
{ "id": "c-18", "type": "completed", "payload": { "success": false, "error_code": "invalid_state", "command": "playback.toggle-pause", "state": "IDLE" } }
```

## 8. Error codes

| Code | Used for |
|---|---|
| `invalid_state` | Command not allowed in the current state. |
| `invalid_argument` | Parameter out of range or unknown. |
| `unauthorized` | Missing or wrong token or Origin. |
| `invalid_key_format` | Key not exactly 16 characters A-Z, a-z, 0-9. |
| `internal_error` | The key could not be processed (CA SDK error); the dialog stays open. |
| `pipeline_error` | The media pipeline failed (start failure, or playback stopped). |
| `key_invalid` | Key verification on the ECM failed. |
| `aborted` | A service start was replaced by a newer channel change. |
| `service_unavailable`, `rtsp_setup_failed`, `no_stream`, `pat_pmt_timeout`, `ecm_timeout`, `unexpected_pat`, `service_mismatch`, `unsupported_stream`, `descrambling_failed` | Failures of a service start. |
| `reconnect_failed` | All restore attempts failed. |
