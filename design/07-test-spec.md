# 07 Test specification

## 0. Verification plan

| Item | Rule |
|---|---|
| Methods | Every requirement has a verification method in `spec/02-requirements.md`: **Test**, **Inspection** or **Demonstration**. |
| Test | Every FR is verified by its own test T-xx (same number). A TR with the method Test is verified by the test of its parent FR (e.g. TR-22 by T-83, TR-36 by T-34). An HLR is verified when all its FRs are verified. T-DEMO demonstrates playback with and without the correct key. |
| Inspection | HLR-22, FR-86, FR-102, TR-24, TR-26, TR-32, TR-37, TR-40, TR-41, TR-42 and TR-43 are verified by a review of the code and the build against a checklist: one item per requirement, with the file or module where it is met (e.g. TR-24: no key in files, logs or the buffer; zeroing in `reset` and `clear_cw`). FR-86 and FR-102 also have unit tests (T-86, T-102). |
| Demonstration | FR-91 and TR-27 are shown on the target system (T-91) and recorded with a screenshot. |
| Order | Unit tests (CA SDK, DEMUX, buffer index, PSI parser) first, then integration tests with the simulated headend and the scripted WebSocket client, then acceptance tests in the target environment, then T-DEMO. |
| Regression | After every change the unit and integration tests of the changed modules are repeated, and the acceptance tests of the affected FRs (found through `spec/03-traceability.md`). |
| Entry criteria | Build of the receiver and of the test build; simulated headend and test media prepared and checked with ffprobe; test configuration files ready. |
| Exit criteria | All tests Passed, or a Failed or Not verifiable result with an accepted reason; the inspection checklist complete; the results recorded in a test report with their evidence. |

## 1. Test environment

| Item | Description |
|---|---|
| Receiver | Build under test on the target Linux environment; receiver log with monotonic timestamps; GStreamer log and QoS statistics enabled. |
| Headend | Simulated headend (`design/api/headend-interface.md`) with its test scenarios selected per test. |
| Services | S1: `service_id` 101, number 1, "Test One", audio eng (PID 257) and srp (PID 258), EPG events. S2: 102, "Test Two", audio eng only, EPG events. S3: 103, "Test Three", one audio stream without language tag, no EPG events. Service list variant with S4 (only for T-73): S1 to S3 plus S4: `service_id` 104, number 4, "Test Four", empty `rtsp_url`. |
| Subscriber | Subscriber ID 12345; correct seed `Ab3dEf6hIj9kLm2n`; wrong seed `Zz9yXx8wVv7uTt6s`. |
| Test media | Clear source TS prepared with FFmpeg: H.264 1920 x 1080, 30 fps, GOP 1 s with `random_access_indicator`, on-screen time code; AAC tones eng 440 Hz, srp 880 Hz. Origin, FFmpeg command and SHA-256 checksum recorded; contents checked independently with ffprobe. |
| Configuration | Default test configuration; variant with `buffer.duration_s` = 60 for buffer-limit tests. |
| Tools | Scripted WebSocket client (commands without the UI), headend logs, receiver log in the format of `design/api/log-format.md` (ARCH-28; "WebSocket log" means its API records), ffprobe. All logs mask the payload of `key.set` (`"key": "***"`). |
| Test build | Writes `BUFFER oldest=<s> newest=<s> substate=<substate>` log records once per second and, when `test.buffer_dump_path` is set, the start of the buffer to a file. |
| Test clock | System time can be set (e.g. 23:59:50) for the midnight tests. |
| Tolerances | Times are measured from log timestamps; tolerance ± 0.3 s unless stated otherwise. |

Standard preconditions:

| ID | Precondition |
|---|---|
| PRE-A | Receiver started with the default test configuration; headend normal; S1 to S3 in the service list; no key entered. |
| PRE-B | As PRE-A; correct key entered; S1 playing live for at least 60 s; volume 20, not muted. |

When the tests are executed, each result is recorded in a separate test report as **Passed**, **Failed**, **Not executed** or **Not verifiable**, with the evidence (log extract, screenshot, measurement).

## 2. Tests

Every test verifies one FR and has its number (T-xx verifies FR-xx); therefore T-94 (exit) is placed under HLR-15 with the other keyboard tests, the tests T-95 to T-103 of the additional FRs are in the last subsection, and T-DEMO is the demonstration in section 3. **Preconditions and input data** give the starting state and the test data (configuration, headend scenario, test media), **Steps** the actions of the tester or the test script in order, **Expected output** the measurable result. **Level**: Unit (one module tested alone), Integration (several modules together or with the headend, often driven by the scripted WebSocket client), Acceptance (user scenario in the target environment).

### HLR-01 Key entry

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-01 | Key dialog at start | PRE-A | 1. Start the application. | The key dialog is shown; nothing plays; `state.get` returns IDLE and key `none`. | FR-01 | Acceptance |
| T-02 | Masked key input | PRE-A | 1. Type `Ab3d`.<br/>2. Press Backspace. | 1: four masked characters. 2: three masked characters remain. | FR-02 | Acceptance |
| T-03 | Key form check | PRE-A; scripted WebSocket client | Send `key.set` with: `abc`; `Ab3dEf6hIj9kLm2n7` (17 characters); `Ab3d Ef6hIj9kLm2` (space); `Ab3dEf6hIj9kLm2_`. | Every command: `completed`, `success: false`, `invalid_key_format`; no `set_seed` in the log; state stays IDLE; in the UI "Invalid key." is shown and the dialog stays open. | FR-03 | Integration |
| T-04 | Key verification indication | PRE-A; service list available | 1. Type the correct key, press Enter. | "Verifying key..." with a loading indicator is shown from the moment the start of S1 waits for the ECM until `key.state-changed` is `valid` or `invalid`; it is not shown while the service list is missing. | FR-04 | Acceptance |
| T-05 | First service after key entry | PRE-A | 1. Type the correct key, press Enter. | S1 (first in the list) plays live; `service.changed` with `service_id` 101. | FR-05 | Acceptance |
| T-06 | Key entry before the service list | PRE-A; REST server answers `/services` only after 5 s | 1. Enter the correct key within the first 3 s. | "Loading services..." is shown until the list arrives; S1 then starts without further input. | FR-06 | Integration |
| T-07 | Key kept for the session | PRE-B | 1. Press the Right arrow. | S2 plays; the key dialog is not shown. | FR-07 | Acceptance |
| T-08 | Key entry during playback | PRE-B | 1. Press K.<br/>2. Press K again after 1 s.<br/>3. Wait 3 s, press K. | 1: "Key entry is not available during playback." for 3 s ± 0.3 s; 2: no change; 3: the message is shown again. Playback, reception and recording continue (no gap in the receiver log); state PLAYING. | FR-08 | Acceptance |

### HLR-02 Wrong key and retry

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-09 | Key rejection | PRE-A | 1. Type the wrong key, press Enter. | The dialog shows an empty field and "Invalid key. Please try again." in red; nothing plays; state IDLE; the log shows `reset` of the CA SDK and no record channel opened. | FR-09 | Acceptance |
| T-10 | Retry after rejection | After T-09 | 1. Type the correct key, press Enter. | S1 plays; the headend log shows a new SETUP and PLAY for S1. | FR-10 | Acceptance |
| T-11 | Closing the dialog after rejection | After T-09 | 1. Press Esc. | The dialog closes, nothing plays, state IDLE. | FR-11 | Acceptance |

### HLR-03 Next and previous channel

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-12 | Next channel | PRE-B (S1 playing) | 1. Press the Right arrow. | S2 plays. | FR-12 | Acceptance |
| T-13 | Previous channel | PRE-B, S2 playing | 1. Press the Left arrow. | S1 plays. | FR-13 | Acceptance |
| T-14 | Wrap-around at the end of the list | PRE-B, S3 playing | 1. Press the Right arrow. | S1 plays. | FR-14 | Acceptance |
| T-15 | Wrap-around at the start of the list | PRE-B (S1 playing) | 1. Press the Left arrow. | S3 plays. | FR-15 | Acceptance |
| T-16 | Channel change during a channel change | PRE-B; headend delays PLAY of S2 by 2 s | 1. Press the Right arrow.<br/>2. Within 1 s type 1 (a digit only).<br/>3. Press the Right arrow again. | 2: the start of S2 continues. 3: the first command completes with `aborted`; S3 plays; the headend log shows TEARDOWN for the S2 session. | FR-16 | Integration |

### HLR-04 Channel number entry

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-17 | Number confirmed with Enter | PRE-B | 1. Type 3, press Enter. | S3 plays. | FR-17 | Acceptance |
| T-18 | Number confirmed by a pause | PRE-B | 1. Type 2, press no key. | S2 starts 2 s ± 0.2 s after the digit (receiver log). | FR-18 | Acceptance |
| T-19 | Unknown channel number | PRE-B | 1. Type 9, press Enter. | S1 keeps playing; no message; no RTSP request in the headend log. | FR-19 | Acceptance |

### HLR-05 Channel list

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-20 | Opening the channel list | PRE-B | 1. Press Enter. | The list shows 1 Test One, 2 Test Two, 3 Test Three in this order. | FR-20 | Acceptance |
| T-21 | Selecting from the channel list | PRE-B, channel list open | 1. Move to Test Two, press Enter. | The list closes; S2 plays. | FR-21 | Acceptance |

### HLR-06 Info banner

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-22 | Banner after a service change | PRE-B | 1. Press the Right arrow. | The banner shows 2, Test Two and the current and next event of S2 as in the test EPG; it appears not before the first picture of S2 (log timestamps). | FR-22 | Acceptance |
| T-23 | Banner timeout | After T-22 | 1. Measure the time the banner is visible. | 5 s ± 0.3 s. | FR-23 | Acceptance |
| T-24 | Missing event information | PRE-B | 1. Change to S3 (no EPG events). | The banner shows 3 and Test Three; both event fields are empty. | FR-24 | Acceptance |
| T-25 | Banner on request | PRE-B | 1. Press I. | The banner shows the same content as after a service change and hides after 5 s ± 0.3 s. | FR-25 | Acceptance |

### HLR-07 Pause and resume

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-26 | Pause | PRE-B, live | 1. Press P. | Picture frozen, no sound, offset -00:00 or -00:01 shown; substate PAUSED. | FR-26 | Acceptance |
| T-27 | Reception during pause | PRE-B, live; test build (BUFFER log records) | 1. Press P.<br/>2. Wait 60 s. | The `newest` time in the BUFFER log records has advanced by 60 s ± 1 s; RTP reception continues in the log. | FR-27 | Integration |
| T-28 | Resume | PRE-B; test video with on-screen time code | 1. Press P, wait 20 s.<br/>2. Press P. | Playback continues from the paused picture (time code ± 1 s); offset 20 s ± 1 s; substate TIMESHIFT. | FR-28 | Acceptance |
| T-29 | Position outside the kept content | PRE-B with the test configuration `buffer.duration_s` = 60 | 1. Press P, wait 90 s. | The paused position is moved to the oldest kept moment; still PAUSED; offset 60 s ± 1 s; no message. | FR-29 | Integration |

### HLR-08 Jumps in the programme

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-30 | Jump back from live | PRE-B, live | 1. Press R. | Playback 10 s ± 1 s behind live; substate TIMESHIFT. | FR-30 | Acceptance |
| T-31 | Jump while behind live | PRE-B, offset 30 s | 1. Press F.<br/>2. Press R. | 1: offset 20 s ± 1 s. 2: offset 30 s ± 1 s. | FR-31 | Acceptance |
| T-32 | Forward jump at live | PRE-B, live | 1. Press F. | Nothing changes: LIVE, no flush in the log, `completed` with success. | FR-32 | Acceptance |
| T-33 | Jump while paused | PRE-B, paused at offset 20 s | 1. Press R.<br/>2. Press F three times. | 1: still PAUSED, offset 30 s ± 1 s, the picture at the new position is shown (time code). 2: the jump reaches live; LIVE, playing. | FR-33 | Acceptance |
| T-34 | Combined jumps | PRE-B, live | 1. Press R three times, 200 ms apart.<br/>2. Go live; press F, then R within 200 ms. | 1: exactly one `seek(-30)` and one flush in the log; offset 30 s ± 1 s; three `completed` after the jump. 2: one jump of -10 s (F at live adds nothing). | FR-34 | Integration |
| T-35 | Jump limit at the oldest content | PRE-B with `buffer.duration_s` = 60, playing for 90 s | 1. Press R ten times quickly. | The position is the oldest random access point; offset 60 s ± 1 s. | FR-35 | Integration |
| T-36 | Clean picture after a jump | Index with random access points at 0.0, 1.0, 2.0 s; then acceptance with the test stream | 1. Unit: seek to 1.5 s.<br/>2. Acceptance: make 20 jumps of different size. | 1: the position is the point at 1.0 s. 2: no decoding errors in the GStreamer log and no visible artefacts. | FR-36 | Unit |
| T-37 | Offset display while paused | PRE-B, live | 1. Press P, wait 10 s. | The offset is shown during the whole pause and changes every 1 s. | FR-37 | Acceptance |

### HLR-09 Return to live

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-38 | Go live | PRE-B, offset 30 s | 1. Press L. | LIVE shown; offset at most 1 s. | FR-38 | Acceptance |
| T-39 | Forward jump reaching live | PRE-B, offset 10 s | 1. Press F. | Playback continues live; "LIVE" is shown. | FR-39 | Acceptance |

### HLR-10 Volume and mute

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-40 | Initial volume | Fresh start | 1. Start the application and request `state.get`. | Volume 20, not muted. | FR-40 | Integration |
| T-41 | Volume change | PRE-B, volume 20 | 1. Press Up three times.<br/>2. Set 0, press Down.<br/>3. Set 100, press Up.<br/>4. Hold Up for 1 s at 20. | 1: 35. 2: stays 0. 3: stays 100. 4: the level increases by 5 for every key repeat. | FR-41 | Acceptance |
| T-42 | Mute | PRE-B, volume 60 | 1. Press M.<br/>2. Press M. | 1: muted, stored level 60. 2: unmuted at 60. | FR-42 | Acceptance |
| T-43 | Volume change while muted | PRE-B, volume 60, muted | 1. Press Down. | Unmuted, level 55. | FR-43 | Acceptance |
| T-44 | Volume across service changes | PRE-B, volume 35, muted | 1. Press the Right arrow. | On the new pipeline the `volume` element is 0.35 and muted (log). | FR-44 | Integration |

### HLR-11 TV guide

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-45 | Opening the guide | PRE-B; test EPG; test clock set inside an event | 1. Press G. | Opaque panel over the video; three rows with number and name; events placed by start and duration in local time; the current events highlighted. | FR-45 | Acceptance |
| T-46 | Event details | Guide open | 1. Move to an event of S1. | Title, start time, duration and description equal the test EPG. | FR-46 | Acceptance |
| T-47 | Service selection from the guide | Guide open | 1. Move to an event of S2, press Enter. | The guide closes; S2 plays. | FR-47 | Acceptance |
| T-48 | Guide without data | PRE-B; `/epg` answers 500 since start | 1. Press G.<br/>2. Close the guide, press the Right arrow. | 1: "EPG data is currently unavailable." 2: S2 plays. | FR-48 | Acceptance |

### HLR-12 Audio language selection

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-49 | Language list | PRE-B | 1. Press A on S1.<br/>2. Change to S3, press A. | 1: eng and srp. 2: Unknown. | FR-49 | Acceptance |
| T-50 | Language change | PRE-B; test audio: eng 440 Hz, srp 880 Hz | 1. Live: choose srp.<br/>2. Go to offset 30 s, choose eng. | 1 and 2: the tone changes to the selected language from the current position; the video continues without a video flush (log). | FR-50 | Acceptance |
| T-51 | Default language | PRE-A | 1. Enter the correct key. | S1 plays the first audio stream (eng). | FR-51 | Acceptance |
| T-52 | Language preference | PRE-B | 1. Choose srp on S1.<br/>2. Change to S2 (eng only).<br/>3. Change back to S1. | 2: eng plays. 3: srp plays. | FR-52 | Acceptance |

### HLR-13 Recovery from stream interruption

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-53 | Interruption detection | PRE-B | 1. Headend stops RTP for 20 s.<br/>2. Repeat with RTP running and OPTIONS not answered. | 1: RECONNECTING 5 s ± 0.3 s after the last RTP packet. 2: RECONNECTING when the second consecutive OPTIONS request has had no response for 3 s ± 0.3 s. | FR-53 | Integration |
| T-54 | Restore attempts | PRE-B | 1. Headend stops answering for 60 s.<br/>2. Repeat; the headend restarts the stream after 3 s with another control word. | 1: the headend log shows 3 attempts, started 1 s, 2 s and 4 s (± 0.2 s) after the previous failure, each with SETUP and PLAY. 2: every attempt fails with `CA_CW_CHANGED` in the log; no content is descrambled with the new control word. | FR-54 | Integration |
| T-55 | Playback from the buffer during an interruption | PRE-B, offset 30 s | 1. Headend stops RTP for 10 s. | Playback continues for the 10 s without any message. | FR-55 | Acceptance |
| T-56 | Reconnecting indication | PRE-B, live | 1. Headend stops RTP for 10 s. | "Reconnecting..." with indicator 5 s ± 0.5 s after the last data, until the stream is restored. | FR-56 | Acceptance |
| T-57 | Restored playback state | PRE-B, paused at offset 20 s; test build (BUFFER log records) | 1. Headend stops RTP for 6 s, then resumes. | After the restore: still PAUSED, the `oldest` time in the BUFFER log records unchanged, no info banner. | FR-57 | Integration |
| T-58 | Failed restore | PRE-B, offset 30 s; second run paused at offset 30 s | 1. Headend stops RTP permanently.<br/>2. Second run: the same while paused; wait 2 minutes; press P. | 1: after the third attempt reception STOPPED, "Failed to reconnect. Please try again later." shown for 5 s ± 0.3 s while playback continues; at the end of the buffered content playback stops, state IDLE, the message stays until the next key. 2: still PAUSED after 2 minutes with the same picture; after P the content plays to its end, then as in 1. | FR-58 | Acceptance |
| T-59 | Channel change during a restore | PRE-B | 1. Headend stops RTP of S1.<br/>2. During the attempts press the Right arrow. | No further SETUP for S1; S2 plays. | FR-59 | Integration |
| T-60 | Loss of single packets | PRE-B | 1. Headend drops one of every 1000 RTP packets for 60 s. | No RECONNECTING, no message, no flush in the log; discontinuity flags counted in the log. | FR-60 | Integration |

### HLR-14 User messages

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-61 | Failed service start | PRE-B; headend refuses SETUP for S2 | 1. Press the Right arrow.<br/>2. Repeat from PRE-A with the key entered and S1 failing with `no_stream`; then select S2.<br/>3. With S1 playing, the headend sends a video stream the decoder cannot decode. | 1: "The service cannot be started."; nothing plays; state IDLE. 2: key state `entered`; S2 starts without the key dialog and the key is verified on its ECM. 3: playback stops, "The service cannot be started.", state IDLE, `pipeline_error` in the log. | FR-61 | Acceptance |
| T-62 | Duration of error messages | After T-61 | 1. Wait 30 s.<br/>2. Press the Left arrow. | 1: the message is still shown. 2: the message disappears. | FR-62 | Acceptance |
| T-63 | Retry by selecting again | After T-61, headend accepts S2 again | 1. Select S2 with number entry. | S2 plays. | FR-63 | Acceptance |
| T-64 | Keys without meaning | IDLE; then ZAPPING with a delayed PLAY | 1. In IDLE press P, R, F.<br/>2. In ZAPPING press K.<br/>3. In IDLE with an accepted key press K. | No message; state unchanged; the WebSocket log shows `completed` with `invalid_state` for each; step 3: the key dialog does not open. | FR-64 | Integration |

### HLR-15 Keyboard as remote control

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-65 | Key map | PRE-B | 1. Press every key of the key map once, in a state where it is allowed. | Each key performs exactly its function in the key map (checklist). | FR-65 | Acceptance |
| T-66 | Keys in panels | PRE-B | 1. Channel list open: press Up, Down, Left, Right. | The highlight moves in the list; channel and volume do not change. | FR-66 | Acceptance |
| T-67 | Closing a panel | PRE-B | 1. Open the channel list, guide and language list in turn; close each with Esc, then with Backspace.<br/>2. Open the key dialog, type two characters, press Backspace, then Esc. | 1: each panel closes and the TV view is shown. 2: Backspace deletes one character and the dialog stays open; Esc closes it. | FR-67 | Acceptance |
| T-94 | Exit | PRE-B | 1. Press Ctrl+Q while S1 is playing.<br/>2. Start again, open the key dialog (fresh start, no key), press Ctrl+Q. | 1 and 2: the receiver log shows `EXIT trigger=ctrl_q`, `MP_OP op=close`, `CA_OP op=reset`; in 1 the headend log shows TEARDOWN; the process has ended (no process of the application remains). | FR-94 | Acceptance |

### HLR-16 Service list from the OTT middleware

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-68 | Service list download | PRE-A; test clock 23:59:50 | 1. Start the application.<br/>2. Wait until 00:00:10. | The headend log shows `GET /services` at start and at 00:00 local time. | FR-68 | Integration |
| T-69 | Failed service list download | PRE-B; `/services` answers 500 from 23:59 | 1. Wait over midnight.<br/>2. Repeat with an empty array. | The previous list is kept; retries 60 s ± 1 s after the failure and then every 300 s ± 1 s; same for the empty array. | FR-69 | Integration |
| T-70 | No service list | First start; REST server down | 1. Enter the correct key.<br/>2. Start the REST server. | 1: "The service list is currently unavailable." 2: S1 starts without further input. | FR-70 | Acceptance |
| T-71 | Service removed during playback | PRE-B, S2 playing | 1. Headend removes S2 and the list is refreshed. | Playback stops; empty screen with "The service is currently unavailable."; state IDLE. | FR-71 | Integration |
| T-72 | Service identity | PRE-B | 1. Refresh the list with number 2 now `service_id` 202.<br/>2. Type 2, Enter. | The service 202 starts (its `rtsp_url` in the headend log), not 102. | FR-72 | Integration |
| T-73 | Invalid stream address | PRE-B with the service list variant with S4 | 1. Type 4, Enter. | "The service is currently unavailable."; no RTSP request. | FR-73 | Acceptance |

### HLR-17 EPG data from the OTT middleware

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-74 | EPG download | PRE-A; test clock 23:59:50 | 1. Start.<br/>2. Wait until 00:00:10. | At start: `GET /epg?date=<today>` and `GET /epg?date=<tomorrow>`; at 00:00 local time the same for the new dates. An event from 23:30 to 00:30 is shown in the guide before and after midnight; before midnight the banner shows a next event from the next day. | FR-74 | Integration |
| T-75 | Failed EPG download | PRE-B; `/epg` answers 500 from 23:59 | 1. Wait over midnight. | The previous EPG stays in the guide; no message; retries 60 s ± 1 s and then every 300 s ± 1 s. | FR-75 | Integration |
| T-76 | EPG update without restart | First start with `/epg` failing | 1. Let `/epg` succeed.<br/>2. Open the guide. | The guide shows the data without a restart. | FR-76 | Acceptance |

### HLR-18 Stream request and delivery

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-77 | Opening the stream session | PRE-A | 1. Start S1 with the correct key.<br/>2. Change to S2. | Headend log: SETUP and PLAY for S1 and then for S2, each with the `rtsp_url` of the service list unchanged. | FR-77 | Integration |
| T-78 | Time limits of a service start | PRE-B; one headend fault per run | Runs: SETUP delayed 4 s; no RTP; no PAT; no ECM; only malformed ECM sections (wrong length) every 500 ms; video start packet withheld. | Errors at 3 s, 2 s, 2 s, 2 s, 2 s, 2 s (± 0.2 s) with `rtsp_setup_failed`, `no_stream`, `pat_pmt_timeout`, `ecm_timeout`, `ecm_timeout` (measured from the PMT, not restarted by the discarded ECMs), `descrambling_failed`. | FR-78 | Integration |

### HLR-19 Program information from the stream

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-79 | Requested service check | PRE-B; S2 faults per run | Runs: PAT with two programs; `program_number` 999. | "Invalid stream content."; codes `unexpected_pat` and `service_mismatch` in the log. | FR-79 | Integration |
| T-80 | Service components | PRE-B; S2 faults per run | Runs: PMT without video; without audio; without CA descriptor; CA_system_ID 0x1234. | Every run: "Invalid stream content."; code `unsupported_stream`. A CA_PID on which no ECM arrives is covered by T-78 (`ecm_timeout`). | FR-80 | Integration |
| T-81 | Static program information | PRE-B | 1. Headend sends a PMT with a new `version_number` and an added audio stream. | The language list and playback are unchanged; the change is logged. | FR-81 | Integration |

### HLR-20 Content protection and treatment of buffered content

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-82 | Recording only after a verified key | PRE-A | 1. Enter the wrong key, then the correct key. | No `append` before `CA_OK` in the log; after the wrong key the buffer is empty. | FR-82 | Integration |
| T-83 | Scrambled buffer | PRE-B; test build with `test.buffer_dump_path` set in the configuration | 1. Let the receiver write the first 10 s of the buffer to the dump file. | The dumped packets equal the received TS packets byte for byte; video and audio packets have `transport_scrambling_control` 10. | FR-83 | Integration |
| T-84 | Descrambling check | PRE-B; S2 scrambled with another control word than in its ECM | 1. Change to S2. | "The content cannot be descrambled."; state IDLE. | FR-84 | Acceptance |
| T-85 | Deleting the buffer | PRE-B; test build (BUFFER log records) | 1. Change to S2. | After the change the `oldest` time in the BUFFER log records is not earlier than the start of S2. | FR-85 | Integration |
| T-86 | Erasing all keys | CA SDK unit test with memory inspection; code inspection | 1. `set_seed`, `process_ecm`, then `reset`. | User key and CW memory are all zero. Inspection: no key in files or logs. | FR-86 | Unit |

### HLR-21 Interface between the Web UI and the middleware

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-87 | Command acceptance and completion | PRE-B; scripted WebSocket client | 1. Send `service.next` with `id` `t-87`. | First `accepted`, later `completed`, both with `id` `t-87`. | FR-87 | Integration |
| T-88 | Rejected command | IDLE; scripted client | 1. Send `playback.toggle-pause`. | Only `completed`: `success: false`, `invalid_state`, `command`, `state` IDLE; no `accepted`. | FR-88 | Integration |
| T-89 | State on connection | PRE-B, paused (position events every 1 s) | 1. Connect, `session.auth`, `state.get`. | The snapshot arrives before any event; the first event after it has the number `last_event_seq` + 1 and the following events have no gap. | FR-89 | Integration |
| T-90 | Lost UI connection | PRE-B | 1. Terminate the web content process.<br/>2. Repeat while "Reconnecting..." is shown.<br/>3. Repeat while the message of a failed start is shown. | 1: playback continues without a gap; the Native Shell reloads the Web UI, which reconnects within 1 s ± 0.2 s and shows the correct state. 2 and 3: the same message is shown again after the reconnection. | FR-90 | Integration |

### HLR-22 Execution environment and layered architecture

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-91 | One window with video and user interface | PRE-B | 1. Open the channel list and the banner. | One window; the user interface is drawn over the video; the video is visible behind the semi-transparent banner. (Demonstration) | FR-91 | Acceptance |

### HLR-23 Supported stream formats and limits

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-92 | Playback within the stream limits | Test stream 1920 x 1080, 30 fps, 8 Mbit/s video, 2 x 192 kbit/s audio, 10 Mbit/s total | 1. Play for 10 minutes. | No frames dropped by the receiver (GStreamer QoS statistics); the queue in front of the descrambler does not grow (log). | FR-92 | Acceptance |

### HLR-24 Receiver configuration

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-93 | Configuration at start | Test configuration files | Runs: missing file; invalid JSON; no `subscriber_id`; `salt_hex` of 30 characters; `buffer.duration_s` = 7200; `timeouts.ecm_s` = 0; local HTTP port already in use; valid file. | Every run except the last: the error is written to the log and the standard error output and the application does not start. Valid file: the application starts. | FR-93 | Integration |

### Additional tests

Tests of the additional FRs (FR-95 to FR-103, requirements section 2.25).

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-95 | Showing the typed key | PRE-A | 1. Type `Ab3d`.<br/>2. Press Tab.<br/>3. Press Tab.<br/>4. Press Enter. | 2: `Ab3d` is shown. 3: masked again. 4: the confirmed key is `Ab3d` (the value is unchanged). | FR-95 | Acceptance |
| T-96 | Reopening the dialog after rejection | After T-11 | 1. Press K. | The key dialog opens again. | FR-96 | Acceptance |
| T-97 | Offset display after a jump | PRE-B, live | 1. Press R. | The offset is shown for 5 s ± 0.3 s and then hidden. | FR-97 | Acceptance |
| T-98 | Audio stream without a language tag | PRE-B | 1. Choose srp on S1.<br/>2. Change to S3, choose "Unknown".<br/>3. Change to S1. | 2: the untagged audio plays on S3. 3: S1 plays srp (the preference is unchanged). | FR-98 | Acceptance |
| T-99 | Keys in the key dialog | PRE-A | 1. Key dialog open: press Up, G, P, M, 5, Backspace.<br/>2. Press Enter. | 1: Up has no effect; G, P, M and 5 are added to the key field (no guide, pause or mute); Backspace deletes the 5. 2: the key `GPM` is confirmed and rejected by the form check ("Invalid key."). Ctrl+Q in the dialog is covered by T-94. | FR-99 | Acceptance |
| T-100 | Closing the stream session | PRE-A | 1. Start S1 with the correct key, change to S2.<br/>2. Press Ctrl+Q.<br/>3. Start again, start S1, then close the window with Alt+F4. | Headend log: 1: TEARDOWN S1 before SETUP S2. 2 and 3: TEARDOWN at exit; the receiver log shows `EXIT` with the trigger (`ctrl_q`, `window_close`) and `CA_OP op=reset`. | FR-100 | Integration |
| T-101 | Keeping the buffer on restore | PRE-B; test build (BUFFER log records) | 1. Interrupt RTP for 6 s. | The `oldest` time in the BUFFER log records is unchanged after the restore. | FR-101 | Integration |
| T-102 | Erasing the control word on a service change | CA SDK unit test with memory inspection; code inspection | 1. `clear_cw` after a CW.<br/>2. Inspect the channel change path. | 1: CW memory is zero. 2: `clear_cw` is called after `close` of the Media Player on every service change. | FR-102 | Unit |
| T-103 | Channel change time | PRE-B; headend without faults | 1. Press Channel up 10 times, waiting for the picture each time.<br/>2. Type 2, Enter.<br/>3. Open the channel list, choose S1, Enter. | For every change: time from the `CMD` record of the command to the next `MPA FIRST_FRAME` record ≤ 3 s. | FR-103 | Acceptance |

## 3. Demonstration of playback with and without the correct key

| ID | Title | Preconditions and input data | Steps | Expected output | FR | Level |
|---|---|---|---|---|---|---|
| T-DEMO | Playback with and without the correct key | PRE-A; S2 of the headend scrambled with another control word than in its ECM | 1. Enter the correct seed.<br/>2. Exit, restart, enter the wrong seed.<br/>3. Enter the correct seed.<br/>4. Change to S2. | 1: S1 plays; pause and jump back work. 2: "Invalid key. Please try again.", nothing plays, buffer empty. 3: S1 plays. 4: "The content cannot be descrambled.", nothing plays. | FR-05, FR-09, FR-10, FR-84 | Acceptance |
