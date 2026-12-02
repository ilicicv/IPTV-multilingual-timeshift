# ARCH-28 Log format

## 1. Purpose and parties

The receiver log is the evidence for most tests in `design/07-test-spec.md`. This interface lists the records that the receiver **must** write and their exact form, so that an implementation produces them and the tests can be evaluated.

| Party | Role |
|---|---|
| All receiver modules (ARCH-02 to ARCH-15) | Write the records of their area. |
| Web UI (ARCH-01) | Writes UI records with `console.info`; the Native Shell forwards them to the receiver log. |
| Tests and testers | Read the log. |

## 2. Binding

| Item | Rule |
|---|---|
| Output | One text file (path chosen at start, e.g. next to the configuration) and the standard error output; UTF-8, one record per line. |
| Line format | `<t> <module> <RECORD> key=value key=value ...` |
| `<t>` | Monotonic time in seconds with 3 decimals since application start (e.g. `12.345`). |
| `<module>` | `SHELL`, `API`, `ZAP`, `SEM`, `RTSP`, `PSI`, `CAC`, `CFG`, `MP`, `IN`, `DMX`, `MPA`, `CA`, `UI`. |
| Values | No spaces inside a value; text values that may contain spaces are quoted with `"`. |
| Secrets | The key, the user key and the control word are never written; the payload of `key.set` is written as `key=***`. |
| Order | Records of one thread are in time order; records of different threads are ordered by `<t>`. |

## 3. Mandatory records

| Module | Record | Keys | Written when |
|---|---|---|---|
| CFG | `CONFIG_ERROR` | `cause` | Start stopped by the configuration, `init` or the HTTP port. |
| SHELL | `EXIT` | `trigger` (`ctrl_q`, `window_close`) | Shutdown started. |
| SHELL | `UI_RELOAD` | — | Web UI reloaded after `web-process-terminated`. |
| API | `WS_CONNECT`, `WS_CLOSE` | `result` (`ok`, `unauthorized`) | WebSocket connection opened or closed. |
| API | `CMD` | `id`, `type`, payload keys (`key=***` for `key.set`) | Command received. |
| API | `ACCEPTED` | `id` | `accepted` sent. |
| API | `COMPLETED` | `id`, `success`, `code`, `state` | `completed` sent. |
| API | `EVENT` | `seq`, `type` | Event sent. |
| ZAP | `STATE` | `state`, `substate`, `reception` | Any change of the receiver state, substate or reception state. |
| ZAP | `PHASE` | `phase` (`setup`, `first_data`, `psi`, `ecm`, `check`, `first_frame`), `result` (`ok`, error code) | End of a ZAPPING phase. |
| ZAP | `ERROR` | `code`, `cause` | Every error code reported (start, playback, restore). |
| ZAP | `SEEK` | `total_s`, `presses` | Combined R/F jump requested. |
| SEM | `REST_REQ`, `REST_RSP` | `path`, `date`, `status` | REST request and response. |
| RTSP | `RTSP_REQ`, `RTSP_RSP` | `method`, `cseq`, `url`, `status` | Every RTSP request and response or time-out (`status=timeout`). |
| RTSP | `KEEPALIVE` | `result` (`ok`, `fail`) | Every keepalive. |
| RTSP | `RESTORE` | `attempt`, `result` (`ok`, `fail`, `cw_changed`, `pid_changed`) | Every restore attempt. |
| IN | `FIRST_DATA` | — | First packet group after `input_open`. |
| DMX | `SECTION` | `table` (`PAT`, `PMT`, `ECM`), `pid`, `version` | First valid section of a table, and every PMT with another `version_number`. |
| IN | `LOSS` | `count` | Lost RTP packets (at most one record per second, with the count). |
| CA | `CA_OP` | `op` (`init`, `set_seed`, `process_ecm`, `clear_cw`, `reset`), `result` | Every CA SDK operation except `descramble`. |
| CA | `CA_RATE` | `packets_per_s`, `queue` | Once per second while descrambling (queue length in front of the CA SDK). |
| MP | `MP_OP` | `op`, `result`, `offset_s` | Every Media Player operation (`open`, `pause`, `resume`, `seek`, `go_live`, `select_audio`, `close`, `mark_reconnect`). |
| MP | `RECORD` | `first=1` | First `append` after `open`. |
| MP | `FLUSH` | `reason` (`seek`, `go_live`, `reconnect`, `audio`) | Every pipeline flush. |
| MP | `CHECK` | `result` (`ok`, `failed`), `cause` (`check_failed`, `no_video_start`) | Descrambling check. |
| MPA | `FIRST_FRAME` | — | First picture after `create`. |
| MPA | `PIPELINE` | `state`, `volume`, `mute` | Pipeline created, state changed, volume or mute changed. |
| DMX | `PLAYBACK_PIDS` | `video_pid`, `audio_pid` | Playback PIDs selected or the audio PID changed. |
| DMX | `PLAYBACK_FLUSH` | `which` (`all`, `audio`) | Every flush of the playback input. |
| MPA | `PIPELINE_ERROR` | `detail` | GStreamer error. |
| MPA | `QOS` | `dropped` | Once per minute: frames dropped by the receiver. |
| UI | `BANNER` | `shown` or `hidden`, `service_id` | Info banner shown or hidden. |
| UI | `MESSAGE` | `shown` or `hidden`, `code` | Catalog message shown or hidden. |
| UI | `OFFSET` | `shown` or `hidden` | Offset from live shown or hidden. |
| MP (test build only) | `BUFFER` | `oldest`, `newest`, `substate` | Once per second. |

## 4. Example

```
12.345 API CMD id=c-17 type=timeshift.rewind
12.346 API ACCEPTED id=c-17
12.748 ZAP SEEK total_s=-10 presses=1
12.749 MP MP_OP op=seek result=ok offset_s=10
12.750 MP FLUSH reason=seek
12.801 ZAP STATE state=PLAYING substate=TIMESHIFT reception=RECEIVING
12.802 API COMPLETED id=c-17 success=true
20.100 API CMD id=c-18 type=key.set key=***
```
