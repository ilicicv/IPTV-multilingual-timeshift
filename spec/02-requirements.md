# 02 Requirements

## 1. High-level requirements (HLR)

| ID | Title | Requirement | Source | Parent | Verification |
|---|---|---|---|---|---|
| HLR-01 | Key entry | When the receiver starts without a key, the receiver shall ask the user for a personal key in a masked entry dialog, shall accept only a key of exactly 16 letters and digits, and after a key of valid form shall start the first service of the service list and verify the key on it; the key shall be asked only once per session and shall not be changeable during playback. | User goal | US-01 | Test |
| HLR-02 | Wrong key and retry | When the entered key does not give access to the service, the receiver shall play and record nothing, shall tell the user that the key is invalid, and shall let the user enter the key again or close the dialog. | User goal | US-02 | Test |
| HLR-03 | Next and previous channel | While the service list contains at least one service, the receiver shall let the user switch to the next and the previous service in the order of the service list, wrapping around at both ends, and a new channel change requested during a channel change shall replace the one in progress. | User goal | US-03 | Test |
| HLR-04 | Channel number entry | While no panel is open, the receiver shall let the user select a service by typing its channel number, confirmed with Enter or by a pause of 2 s, and a number that no service has shall leave the current service unchanged without a message. | User goal | US-04 | Test |
| HLR-05 | Channel list | The receiver shall provide a channel list panel that shows the number and name of every available service and from which the user can select a service to play. | User goal | US-05 | Test |
| HLR-06 | Info banner | After every completed service change, the receiver shall show for 5 s a banner with the service number and name and the current and next event of the service, leaving an event field empty when its information is missing. | User goal | US-06 | Test |
| HLR-07 | Pause and resume | While a service is playing, the receiver shall let the user pause the programme and continue it later from the paused moment, while reception and recording of the service continue, within the last 30 minutes of received content. | User goal | US-09 | Test |
| HLR-08 | Jumps in the programme | While a service is playing, the receiver shall let the user jump 10 s back or forward in the received content, shall combine quick consecutive presses into one jump, shall limit jumps to the oldest kept content and to the live programme, and shall start every jump on a clean picture. | User goal | US-10 | Test |
| HLR-09 | Return to live | While the user watches earlier content or the programme is paused, the receiver shall let the user return to the live programme with one key and shall indicate when the live programme is shown. | User goal | US-11 | Test |
| HLR-10 | Volume and mute | The receiver shall let the user change the volume of its own sound in 21 levels from 0 to 100 and mute and unmute it, and shall keep the volume and the mute state across service changes for the session. | User goal | US-07 | Test |
| HLR-11 | TV guide | The receiver shall provide a TV guide that shows the events of all services for the current day on a time grid, highlights the current events, shows the details of the selected event and lets the user select a service from it. | User goal | US-08 | Test |
| HLR-12 | Audio language selection | While a service is playing, the receiver shall let the user select one of the audio languages of the service, also for content that is already buffered, and shall apply the chosen language as the session preference to the next services that offer it. | User goal | US-12 | Test |
| HLR-13 | Recovery from stream interruption | When the stream of the playing service stops, the receiver shall try to restore it automatically, shall keep playing already received content during the attempts, shall return to the previous playback state when the stream is restored, and shall stop restoring after 3 failed attempts. | User goal | US-13 | Test |
| HLR-14 | User messages | When an operation fails, and while the key is verified, the service list is loading or the stream is being restored, the receiver shall show a short English message from one message catalog, and it shall show no message for a key that has no meaning in the current state. | User goal | US-14 | Test |
| HLR-15 | Keyboard as remote control | The receiver shall be controlled with the keyboard through a fixed key map, in which the arrow keys act inside an open panel instead of changing the channel or the volume. | User goal | US-15 | Test |
| HLR-16 | Service list from the OTT middleware | The receiver shall obtain the service list from the OTT middleware REST server at start and once a day at midnight, shall use it as the only source of the available services and their stream addresses, and shall retry automatically when the list cannot be obtained. | System boundary | — | Test |
| HLR-17 | EPG data from the OTT middleware | The receiver shall obtain the EPG of the current and the next day for all services from the OTT middleware REST server at start and at midnight, and when a download fails it shall keep the last valid data and retry without informing the user. | System boundary | — | Test |
| HLR-18 | Stream request and delivery | The receiver shall request the stream of a service with RTSP and receive it as MPEG-TS over RTP/UDP unicast, and every phase of starting a service shall be limited in time and end with a defined error when its limit expires. | System boundary | — | Test |
| HLR-19 | Program information from the stream | The receiver shall determine the components of a service (video, audio languages, content protection) only from the PAT and PMT parsed from the received transport stream, and shall verify that the stream carries the requested service. | System boundary | — | Test |
| HLR-20 | Content protection and treatment of buffered content | The receiver shall descramble protected content only inside the receiver, with a control word obtained from the ECM by means of the user key; the timeshift buffer shall hold the content scrambled, keys shall exist only in memory, and content shall be descrambled only when it is played. The protection is the simplified ECM-lite model with DVB-CISSA-style scrambling, not a production-grade system. | System boundary | — | Test |
| HLR-21 | Interface between the Web UI and the middleware | The Web UI shall communicate with the DTV Middleware only through an authorised local interface with asynchronous commands, separate acceptance and completion messages and events, and only the DTV Middleware shall decide whether a command is allowed in the current state. | System boundary | — | Test |
| HLR-22 | Execution environment and layered architecture | The receiver shall run on Linux as one native process with one window, showing a web user interface in WebKitGTK over video rendered natively by GStreamer, and shall be organised in the layers Applications, Middleware / AL, Platform / PAL / OS and Drivers / HAL, with platform dependencies behind defined interfaces. | Technical constraint | — | Inspection |
| HLR-23 | Supported stream formats and limits | The receiver shall play services with H.264/AVC video up to 1920 x 1080 at 30 fps and AAC-LC audio, with a total stream bitrate of up to 10 Mbps. | Technical constraint | — | Test |
| HLR-24 | Receiver configuration | The receiver shall read its provisioning data and general settings from a read-only configuration file at start, and shall not start when the file is missing or invalid or the receiver cannot be initialised with it. | Technical constraint | — | Test |

## 2. Functional requirements (FR)

Message texts are those of the message catalog (section 4); keys are those of the key map (section 5).

### 2.1 Key entry (HLR-01)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-01 | Key dialog at start | When the receiver starts and no key has been entered in the session, the receiver shall open the key entry dialog automatically. | HLR-01 | Test |
| FR-02 | Masked key input | While the key entry dialog is open, the receiver shall show every typed character masked. | HLR-01 | Test |
| FR-03 | Key form check | When the user confirms a key that is not exactly 16 characters from A-Z, a-z and 0-9, the receiver shall show "Invalid key." in the dialog, keep the dialog open and not start any key verification; it shall not remove spaces or change the letter case of the typed key. | HLR-01 | Test |
| FR-04 | Key verification indication | While the key is being verified on the ECM of a starting service, the receiver shall show "Verifying key..." and a loading indicator in place of the input field until the result of the verification is known. | HLR-01 | Test |
| FR-05 | First service after key entry | When the user confirms a key of valid form and the service list is available, the receiver shall start the first service of the service list and verify the key on that service. | HLR-01 | Test |
| FR-06 | Key entry before the service list | When the user confirms a key of valid form and the first service list download is still in progress, the receiver shall show "Loading services...", keep the key, and start the first service as soon as a service list with at least one service arrives. | HLR-01 | Test |
| FR-07 | Key kept for the session | When the user changes the service after a successful key verification, the receiver shall start the new service without asking for the key again. | HLR-01 | Test |
| FR-08 | Key entry during playback | When a service is playing and the user presses K, the receiver shall not open the key dialog, shall continue playback, reception and recording unchanged, and shall show "Key entry is not available during playback." for 3 s, ignoring further presses of K while the message is visible. | HLR-01 | Test |

### 2.2 Wrong key and retry (HLR-02)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-09 | Key rejection | When the key verification on the ECM of the service fails, the receiver shall stop starting the service, record nothing, erase the key from memory, and show the open key dialog with an empty input field and "Invalid key. Please try again." in red under it. | HLR-02 | Test |
| FR-10 | Retry after rejection | When the key has been rejected and the user confirms a new key of valid form, the receiver shall start the same service again and verify the new key on it. | HLR-02 | Test |
| FR-11 | Closing the dialog after rejection | When the key has been rejected and the user closes the dialog, the receiver shall stay without playback. | HLR-02 | Test |

### 2.3 Next and previous channel (HLR-03)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-12 | Next channel | When a service is playing and the user presses the next-channel key, the receiver shall start the next service in the order of the current service list. When nothing is playing, "next" is counted from the last selected service, or from the first service of the list if that service is no longer in it. | HLR-03 | Test |
| FR-13 | Previous channel | When a service is playing and the user presses the previous-channel key, the receiver shall start the previous service in the order of the current service list. When nothing is playing, "previous" is counted from the last selected service, or from the first service of the list if that service is no longer in it. | HLR-03 | Test |
| FR-14 | Wrap-around at the end of the list | When the last service of the service list is playing and the user presses the next-channel key, the receiver shall start the first service of the list. | HLR-03 | Test |
| FR-15 | Wrap-around at the start of the list | When the first service of the service list is playing and the user presses the previous-channel key, the receiver shall start the last service of the list. | HLR-03 | Test |
| FR-16 | Channel change during a channel change | When a channel change is in progress and the user requests another channel change (next, previous, a confirmed channel number, or a selection from a list), the receiver shall abandon the change in progress and start the service selected last; typing digits alone does not abandon it. | HLR-03 | Test |

### 2.4 Channel number entry (HLR-04)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-17 | Number confirmed with Enter | When no panel is open and the user types a channel number and presses Enter, the receiver shall start the service with that number. | HLR-04 | Test |
| FR-18 | Number confirmed by a pause | When no panel is open and the user types a channel number and presses no key for 2 s, the receiver shall start the service with that number. | HLR-04 | Test |
| FR-19 | Unknown channel number | When the user confirms a channel number that no service in the service list has, the receiver shall keep the current service and show no message. | HLR-04 | Test |

### 2.5 Channel list (HLR-05)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-20 | Opening the channel list | When no panel is open, no channel number is being entered and the user presses Enter, the receiver shall open the channel list panel with the number and name of every service of the current service list. | HLR-05 | Test |
| FR-21 | Selecting from the channel list | When the channel list is open and the user presses Enter on the highlighted service, the receiver shall close the list and start that service. | HLR-05 | Test |

### 2.6 Info banner (HLR-06)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-22 | Banner after a service change | When the first picture of a newly selected service is shown, the receiver shall show the info banner with the service number and name and the title and time of the current and the next event of the service. The current and the next event are determined at the moment the banner is shown. | HLR-06 | Test |
| FR-23 | Banner timeout | When the info banner has been visible for 5 s, the receiver shall hide it. | HLR-06 | Test |
| FR-24 | Missing event information | When the info banner is shown and the current or the next event of the service is not known, the receiver shall leave the field of that event empty. | HLR-06 | Test |
| FR-25 | Banner on request | When a service is playing and the user presses I, the receiver shall show the info banner with the same content and timeout as after a service change. The current and the next event are determined at the moment the banner is shown. | HLR-06 | Test |

### 2.7 Pause and resume (HLR-07)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-26 | Pause | When a service is playing (live or behind live) and the user presses P, the receiver shall stop the picture and the sound at the current position and show the offset from the live programme in the form -mm:ss. | HLR-07 | Test |
| FR-27 | Reception during pause | While playback is paused, the receiver shall continue to receive the service and to record it in the timeshift buffer. | HLR-07 | Test |
| FR-28 | Resume | When playback is paused and the user presses P, the receiver shall continue playback from the paused position. | HLR-07 | Test |
| FR-29 | Position outside the kept content | When the paused or played position falls outside the last 30 minutes kept by the receiver, the receiver shall move it to the oldest kept moment, keep the current playback state (paused or playing) and show no message. | HLR-07 | Test |

### 2.8 Jumps in the programme (HLR-08)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-30 | Jump back from live | When the live programme is playing and the user presses R, the receiver shall continue playback 10 s behind the live programme. | HLR-08 | Test |
| FR-31 | Jump while behind live | When playback is behind the live programme and the user presses R or F, the receiver shall move the playback position 10 s back or forward. | HLR-08 | Test |
| FR-32 | Forward jump at live | When the live programme is playing and the user presses F, the receiver shall do nothing. | HLR-08 | Test |
| FR-33 | Jump while paused | When playback is paused and the user presses R or F, the receiver shall move the paused position 10 s back or forward, show the picture at the new position and stay paused, unless the forward jump reaches the live programme, in which case it shall play the live programme. | HLR-08 | Test |
| FR-34 | Combined jumps | When the user presses R or F several times with less than 400 ms between presses, the receiver shall make one jump by the sum of the presses 400 ms after the last press, counting each press only as far as the content allows (between the oldest kept moment and the live programme). | HLR-08 | Test |
| FR-35 | Jump limit at the oldest content | When a jump back would go beyond the oldest moment kept by the receiver, the receiver shall jump to that oldest moment. | HLR-08 | Test |
| FR-36 | Clean picture after a jump | When the receiver makes a jump to a time t, it shall start playback at the last picture at or before t from which the picture can be decoded without artefacts. | HLR-08 | Test |
| FR-37 | Offset display while paused | While playback is paused, the receiver shall show the offset of the playback position from the live programme in the form -mm:ss. | HLR-08 | Test |

### 2.9 Return to live (HLR-09)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-38 | Go live | When playback is paused or behind the live programme and the user presses L, the receiver shall play the live programme and show "LIVE". | HLR-09 | Test |
| FR-39 | Forward jump reaching live | When playback is behind the live programme and a forward jump reaches or passes the end of the received content, the receiver shall continue with the live programme and show "LIVE". | HLR-09 | Test |

### 2.10 Volume and mute (HLR-10)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-40 | Initial volume | When the application starts, the receiver shall set the volume to 20 and the sound to unmuted. | HLR-10 | Test |
| FR-41 | Volume change | When the user presses the volume-up or volume-down key, the receiver shall change the volume by 5 within the range 0 to 100, and while the key is held it shall repeat the change. | HLR-10 | Test |
| FR-42 | Mute | When the user presses M, the receiver shall switch the mute state, and when it unmutes it shall restore the volume level set before muting. | HLR-10 | Test |
| FR-43 | Volume change while muted | When the sound is muted and the user presses the volume-up or volume-down key, the receiver shall unmute the sound and change the volume by 5 from the level set before muting. | HLR-10 | Test |
| FR-44 | Volume across service changes | When the service changes, the receiver shall keep the volume level and the mute state. | HLR-10 | Test |

### 2.11 TV guide (HLR-11)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-45 | Opening the guide | When the user presses G, the receiver shall open the TV guide as an opaque panel over the video, with one row per service (number and name) and the events of the current day placed on a time axis by start time and duration in local time, the current events highlighted. | HLR-11 | Test |
| FR-46 | Event details | When the TV guide is open and the user moves through services and time slots, the receiver shall show the title, start time, duration and description of the selected event. | HLR-11 | Test |
| FR-47 | Service selection from the guide | When the TV guide is open and the user presses Enter on an event, the receiver shall close the guide and start the service of that event. | HLR-11 | Test |
| FR-48 | Guide without data | When the TV guide is opened and no EPG data is available, the receiver shall show "EPG data is currently unavailable." in the guide and keep all other functions available. | HLR-11 | Test |

### 2.12 Audio language selection (HLR-12)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-49 | Language list | When a service is playing and the user presses A, the receiver shall show the list of the audio languages of the service, showing an audio stream without a language tag as "Unknown". | HLR-12 | Test |
| FR-50 | Language change | When the language list is open and the user selects a language, the receiver shall continue the sound in that language from the current playback position, also for content played from the timeshift buffer, without interrupting the picture. | HLR-12 | Test |
| FR-51 | Default language | When a service starts and the user has not selected a language in the session, the receiver shall play the first audio stream of the service. | HLR-12 | Test |
| FR-52 | Language preference | When a service starts after the user has selected a language in the session, the receiver shall play that language if the service offers it and otherwise the first audio stream of the service, keeping the preference for the next services. | HLR-12 | Test |

### 2.13 Recovery from stream interruption (HLR-13)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-53 | Interruption detection | When no stream data of the playing service arrives for 5 s, or two consecutive session keepalive requests fail, the receiver shall treat the stream as interrupted and start restoring it. | HLR-13 | Test |
| FR-54 | Restore attempts | When the stream is interrupted, the receiver shall make at most 3 attempts to restore it, waiting 1 s, 2 s and 4 s before the attempts, and each attempt shall make the same checks as the start of a service and also check that the PIDs and the control word are the same as before the interruption. | HLR-13 | Test |
| FR-55 | Playback from the buffer during an interruption | When the stream is interrupted while playback is paused or behind the live programme, the receiver shall continue playback from the timeshift buffer without a message until it reaches the end of the received content. | HLR-13 | Test |
| FR-56 | Reconnecting indication | When the stream is interrupted while the live programme is playing, or when playback reaches the end of the received content during an interruption, the receiver shall show "Reconnecting..." with a loading indicator until the stream is restored or the attempts fail. | HLR-13 | Test |
| FR-57 | Restored playback state | When the stream is restored, the receiver shall keep the timeshift buffer, return to the playback state before the interruption (live, paused or behind live) and show no info banner. | HLR-13 | Test |
| FR-58 | Failed restore | When all restore attempts fail, the receiver shall stop restoring, show "Failed to reconnect. Please try again later." for 5 s while playback from the timeshift buffer continues, and when playback reaches the end of the buffered content (or at once when it is live) stop playback and show the message until the next user action. | HLR-13 | Test |
| FR-59 | Channel change during a restore | When the receiver is restoring the stream and the user requests a channel change, the receiver shall stop restoring and start the selected service. | HLR-13 | Test |
| FR-60 | Loss of single packets | When single stream packets are lost, the receiver shall continue playback without restoring the stream and without a message. | HLR-13 | Test |

### 2.14 User messages (HLR-14)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-61 | Failed service start | When the start of a service fails, or the media pipeline fails during playback, the receiver shall stop, play nothing, show the catalog message of the failure and keep the entered key, also when it has not been verified yet. | HLR-14 | Test |
| FR-62 | Duration of error messages | When an error message that ends playback is shown, the receiver shall keep it on screen until the user presses a key that starts an action. | HLR-14 | Test |
| FR-63 | Retry by selecting again | When the start of a service has failed and the user selects the service again (channel list, next or previous channel, or channel number), the receiver shall start the service again. | HLR-14 | Test |
| FR-64 | Keys without meaning | When the user presses a key that is not allowed in the current state (for example P, R or F while nothing is playing or a channel change is in progress, K during a channel change, or K in IDLE when the key has already been accepted), the receiver shall ignore it and show no message. | HLR-14 | Test |

### 2.15 Keyboard as remote control (HLR-15)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-65 | Key map | When no panel is open and the user presses a key of the key map, the receiver shall perform the function assigned to that key. | HLR-15 | Test |
| FR-66 | Keys in panels | When a panel that uses the arrow keys is open (channel list, TV guide, language list), the receiver shall use the arrow keys to move inside the panel and shall not change the channel or the volume. | HLR-15 | Test |
| FR-67 | Closing a panel | When a panel or dialog is open and the user presses Esc, or Backspace in a panel other than the key dialog, the receiver shall close it and return to the TV view. | HLR-15 | Test |
| FR-94 | Exit | When the user presses Ctrl+Q, in any state, or the system requests to close the window, the receiver shall stop playback, delete the timeshift buffer, close the stream session, erase all keys from memory and exit. | HLR-15 | Test |

### 2.16 Service list from the OTT middleware (HLR-16)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-68 | Service list download | When the receiver starts, and every day at midnight local time, the receiver shall download the service list from the OTT middleware REST server. | HLR-16 | Test |
| FR-69 | Failed service list download | When a service list download fails or returns an empty list, the receiver shall keep the previous list and retry after 1 minute and then every 5 minutes until a download succeeds. | HLR-16 | Test |
| FR-70 | No service list | When the service list download has failed or returned an empty list and no earlier list is available, the receiver shall show "The service list is currently unavailable." and, if a key has been entered, start the first service as soon as a list with at least one service arrives. | HLR-16 | Test |
| FR-71 | Service removed during playback | When a refreshed service list no longer contains the playing service, the receiver shall stop playback and show "The service is currently unavailable." on an empty screen. | HLR-16 | Test |
| FR-72 | Service identity | When a service in a refreshed list has the channel number of a removed service, the receiver shall treat it as a different service, identified by its service ID. | HLR-16 | Test |
| FR-73 | Invalid stream address | When the user selects a service whose stream address is missing or invalid, the receiver shall not start it and shall show "The service is currently unavailable.". | HLR-16 | Test |

### 2.17 EPG data from the OTT middleware (HLR-17)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-74 | EPG download | When the receiver starts, and at midnight local time, the receiver shall download the EPG of the current and the next day (dates in its local time zone) for all services from the OTT middleware REST server. | HLR-17 | Test |
| FR-75 | Failed EPG download | When an EPG download fails, the receiver shall keep the last valid EPG data, show no message, and retry after 1 minute and then every 5 minutes until a download succeeds. | HLR-17 | Test |
| FR-76 | EPG update without restart | When an EPG download succeeds, the receiver shall replace the previous EPG data with the new data and show it without a restart. | HLR-17 | Test |

### 2.18 Stream request and delivery (HLR-18)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-77 | Opening the stream session | When the receiver starts a service, it shall open an RTSP session with the stream address of the service from the service list. | HLR-18 | Test |
| FR-78 | Time limits of a service start | When a phase of starting a service (session set-up, first stream data, PAT and PMT, ECM, descrambling check) does not finish within its time limit, the receiver shall stop the start and report the error code of that phase. | HLR-18 | Test |

### 2.19 Program information from the stream (HLR-19)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-79 | Requested service check | When the PAT of a started service arrives, the receiver shall check that it contains exactly one program and that its program number equals the service ID of the requested service, and otherwise shall stop the start with "Invalid stream content.". | HLR-19 | Test |
| FR-80 | Service components | When the PMT of a started service arrives, the receiver shall take the video, the audio languages and the content protection data of the service from it, and shall stop the start with "Invalid stream content." when the video, every audio stream or the content protection data is missing. | HLR-19 | Test |
| FR-81 | Static program information | While a service is playing, the receiver shall keep the program information found at the start of the service and ignore later changes of the PMT. | HLR-19 | Test |

### 2.20 Content protection and treatment of buffered content (HLR-20)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-82 | Recording only after a verified key | When a service starts, the receiver shall start recording it in the timeshift buffer only after the key has been verified. | HLR-20 | Test |
| FR-83 | Scrambled buffer | While a service is recorded, the receiver shall keep the content in the timeshift buffer scrambled, as received, and shall descramble it only when it is played. | HLR-20 | Test |
| FR-84 | Descrambling check | When the key has been verified at the start of a service, the receiver shall check that the content can be descrambled, and when the check fails it shall stop the start with "The content cannot be descrambled.". | HLR-20 | Test |
| FR-85 | Deleting the buffer | When the service changes or the application exits, the receiver shall delete the timeshift buffer. | HLR-20 | Test |
| FR-86 | Erasing all keys | When the application exits or a key is rejected, the receiver shall erase all keys from memory. | HLR-20 | Inspection |

### 2.21 Interface between the Web UI and the middleware (HLR-21)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-87 | Command acceptance and completion | When the DTV Middleware receives an allowed command, it shall answer first with an acceptance message and later with a completion message carrying the same request ID. | HLR-21 | Test |
| FR-88 | Rejected command | When the DTV Middleware receives a command that is not allowed in the current state, it shall send only a completion message with failure and the code `invalid_state`, and the state shall not change. | HLR-21 | Test |
| FR-89 | State on connection | When the Web UI connects to the DTV Middleware, the Web UI shall request the current state and show it before it processes any event. | HLR-21 | Test |
| FR-90 | Lost UI connection | When the connection between the Web UI and the DTV Middleware is lost, playback shall continue and the Web UI shall reconnect every 1 s. | HLR-21 | Test |

### 2.22 Execution environment (HLR-22)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-91 | One window with video and user interface | When the application starts, the receiver shall show one window in which the user interface is drawn over the video, with the video visible around and behind semi-transparent elements. | HLR-22 | Demonstration |

### 2.23 Supported stream formats and limits (HLR-23)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-92 | Playback within the stream limits | When a service with H.264/AVC video up to 1920 x 1080 at 30 fps, AAC-LC audio and a total bitrate up to 10 Mbps is played, the receiver shall show it without dropped frames caused by the receiver. | HLR-23 | Test |

### 2.24 Receiver configuration (HLR-24)

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-93 | Configuration at start | When the application starts, the receiver shall read the configuration file, and when the file is missing or invalid, a value is outside its allowed range, the CA SDK rejects the provisioning data, or the local HTTP port cannot be opened, it shall report the error in the log and on the standard error output and not start. | HLR-24 | Test |

### 2.25 Additional functional requirements

These FRs were split off from FRs that joined two behaviours; each belongs to the HLR in the Parent column.

| ID | Title | Requirement | Parent | Verification |
|---|---|---|---|---|
| FR-95 | Showing the typed key | When the key entry dialog is open and the user presses Tab, the receiver shall switch between showing the typed text and showing it masked, without changing the typed value. | HLR-01 | Test |
| FR-96 | Reopening the dialog after rejection | When the key has been rejected, the dialog is closed and the user presses K, the receiver shall open the key dialog again. | HLR-02 | Test |
| FR-97 | Offset display after a jump | When the user makes a jump, the receiver shall show the offset of the playback position from the live programme in the form -mm:ss for 5 s. | HLR-08 | Test |
| FR-98 | Audio stream without a language tag | When the user selects an audio stream without a language tag ("Unknown"), the receiver shall play it only on the current service and shall keep the previous language preference. | HLR-12 | Test |
| FR-99 | Keys in the key dialog | While the key dialog is open, only letters, digits, Backspace (deletes the last character), Tab, Enter, Esc and Ctrl+Q shall have an effect. | HLR-15 | Test |
| FR-100 | Closing the stream session | When the receiver leaves a service or the application exits, it shall close the RTSP session of the service. | HLR-18 | Test |
| FR-101 | Keeping the buffer on restore | When the stream of the same service is restored after an interruption, the receiver shall keep the timeshift buffer. | HLR-20 | Test |
| FR-102 | Erasing the control word on a service change | When the service changes, the receiver shall erase the control word of the previous service. | HLR-20 | Inspection |
| FR-103 | Channel change time | When the user changes the channel (next, previous, channel number or channel list) while the stream and the headend work normally, the receiver shall show the first picture of the new service within 3 s of the key press. | HLR-03 | Test |

## 3. Technical requirements (TR)

### 3.1 Format

| ID | Title | Requirement | Parent | Category | Verification |
|---|---|---|---|---|---|
| TR-01 | Transport stream | The receiver shall accept MPEG-2 transport streams of 188-byte packets that carry exactly one service per stream. | FR-79 | Format | Test |
| TR-02 | Video format | The receiver shall decode H.264/AVC video up to 1920 x 1080 pixels, 30 frames per second and 8 Mbit/s. | FR-92 | Format | Test |
| TR-03 | Audio format | The receiver shall decode AAC-LC audio in ADTS format up to 192 kbit/s per audio stream. | FR-92 | Format | Test |
| TR-04 | Total bitrate | The receiver shall process streams with a total bitrate of up to 10 Mbit/s, including all audio streams, the PSI and the ECM. | FR-92 | Format | Test |
| TR-05 | PMT stream types | When parsing the PMT, the receiver shall recognise video by `stream_type` 0x1B and audio by `stream_type` 0x0F, take the audio language from the `ISO_639_language_descriptor` (tag 0x0A) or use `und` when it is missing, use the first video stream when there are several, and ignore all other streams. | FR-80 | Format | Test |
| TR-06 | CA descriptor | When parsing the PMT, the receiver shall take from the program-level CA descriptor (tag 0x09) the CA_system_ID, which shall be 0xF123, and the CA_PID of the ECM. | FR-80 | Format | Test |
| TR-07 | ECM format | The receiver shall accept the ECM as a private section with `table_id` 0x80 on the CA_PID, carrying `crypto_period_id`, a 12-byte nonce, the 16-byte control word encrypted with AES-128-GCM and a 16-byte GCM tag; the byte layout and the GCM AAD are defined by the headend contract. | FR-09 | Format | Test |
| TR-08 | Section validation | The software DEMUX shall deliver to the DTV Middleware only complete single sections (`section_number` = `last_section_number` = 0) with a valid CRC32 and `current_next_indicator` = 1, and the DTV Middleware shall accept only `table_id` 0x00 (PAT), 0x02 (PMT) and 0x80 (ECM). | FR-79 | Format | Test |
| TR-09 | Service identity in the stream | The receiver shall treat the `service_id` of the service list and the `program_number` of the PAT and PMT as the same value. | FR-79 | Format | Test |
| TR-10 | Service list format | The receiver shall obtain the service list with `GET /services`, which returns a JSON array with `service_id`, `number`, `name` and `rtsp_url` for every service. | FR-68 | Format | Test |
| TR-11 | EPG format | The receiver shall obtain the EPG with `GET /epg?date=YYYY-MM-DD` (date in the local time zone of the receiver), which returns the events of all services that start on that date or overlap it, with `service_id`, `title`, `start` (ISO 8601 with time zone), `duration_s` and `description`, and shall convert the event times to its local time zone. | FR-74 | Format | Test |

### 3.2 Protocol

| ID | Title | Requirement | Parent | Category | Verification |
|---|---|---|---|---|---|
| TR-12 | RTSP requests | The receiver shall use RTSP 1.0 with the requests OPTIONS, SETUP, PLAY and TEARDOWN only, without DESCRIBE, and shall open the `rtsp_url` of the service list unchanged. | FR-77 | Protocol | Test |
| TR-13 | RTSP SETUP | The SETUP request shall carry `Transport: RTP/AVP;unicast;client_port=P-P+1` with UDP ports chosen by the receiver and the header `X-Subscriber-Id` with the Subscriber ID from the configuration; later requests shall be identified by the `Session` header. | FR-77 | Protocol | Test |
| TR-14 | RTP transport | The receiver shall receive RTP over UDP unicast with payload type 33 (MP2T), a 90 kHz clock and exactly 7 TS packets (1316 bytes) per datagram, without retransmission or FEC. | FR-77 | Protocol | Test |
| TR-15 | RTP reordering and loss | The receiver shall reorder RTP packets by sequence number within a 100 ms window, discard duplicates and late packets, and for every confirmed loss write a discontinuity marker into the buffer index, so that playback passes the loss with a discontinuity flag and without a pipeline flush. | FR-60 | Protocol | Test |
| TR-16 | Session keepalive | While a session is active, the receiver shall send RTSP OPTIONS at half of the session timeout given in the `Session` header, or every 30 s when no timeout is given, and shall treat two consecutive failed keepalive requests (error status or no response within 3 s) as a stream interruption. | FR-53 | Protocol | Test |
| TR-17 | Time limits | The receiver shall apply the following configurable time limits: RTSP response 3 s per request (SETUP, PLAY and OPTIONS), first RTP packet 2 s after the PLAY response, PAT and PMT 2 s after the first RTP packet, ECM 2 s after the reception of the PMT (not restarted by discarded ECM sections), descrambling check 2 s after the key verification, stream interruption 5 s without RTP, TEARDOWN at exit 1 s (best effort). | FR-78 | Protocol | Test |
| TR-18 | Error codes | The receiver shall report failures with the codes `invalid_key_format`, `internal_error`, `pipeline_error`, `rtsp_setup_failed`, `no_stream`, `pat_pmt_timeout`, `ecm_timeout`, `unexpected_pat`, `service_mismatch`, `unsupported_stream`, `service_unavailable`, `key_invalid`, `descrambling_failed` and `reconnect_failed`, and shall write the specific cause and the mandatory log records of the log format interface (ARCH-28) to the log. | FR-61 | Protocol | Test |
| TR-19 | Restore attempt | Each restore attempt shall send TEARDOWN (best effort), wait 1 s, 2 s or 4 s, send SETUP and PLAY, and repeat the checks of a service start; an attempt in which the PIDs of the PMT differ from those found at the start of the service, or the first ECM gives another control word than the one in use, shall count as failed. | FR-54 | Protocol | Test |

### 3.3 Security

| ID | Title | Requirement | Parent | Category | Verification |
|---|---|---|---|---|---|
| TR-20 | User key derivation | The CA SDK shall derive the 128-bit user key from the key typed by the user with Argon2id (memory 19 MiB, 2 iterations, parallelism 1, 16-byte per-subscriber salt, 16-byte output), using the salt and parameters from the configuration. | FR-05 | Security | Test |
| TR-21 | ECM processing | The CA SDK shall decrypt the ECM with AES-128-GCM and the user key; a successful authentication shall give the control word of the service, a failed authentication shall give `key_invalid` without a retry, and a malformed ECM shall be discarded until the next repetition. | FR-09 | Security | Test |
| TR-22 | Descrambling algorithm | The CA SDK shall descramble every TS packet with `transport_scrambling_control` 10 or 11 independently with AES-128-CBC following the DVB-CISSA approach: the control word as key, the fixed IV 00112233445566778899AABBCCDDEEFF restarted in every packet, the payload after the TS header and adaptation field processed in full 16-byte blocks, and the remaining bytes (fewer than 16) left clear, after which the packet is marked clear (`transport_scrambling_control` 00); packets with `transport_scrambling_control` 00 shall pass unchanged. | FR-83 | Security | Test |
| TR-23 | Descrambling check | After the key verification the receiver shall descramble the first video TS packet with `payload_unit_start_indicator` = 1 and check that its payload starts with the PES start code 00 00 01. The check is reliable because the TS header is not scrambled, so the start packet is found by its header, and a payload descrambled with a wrong control word starts with 00 00 01 only with a probability of about 2^-24. A failed check and a missing video start packet within 2 s both give `descrambling_failed`; the log record names the cause (`check_failed` or `no_video_start`). | FR-84 | Security | Test |
| TR-24 | Key storage | The typed key shall not be stored; the user key and the control word shall exist only in the memory of the CA SDK, never in files, logs or the timeshift buffer, and their memory shall be overwritten with zeros when they are erased. The payload of `key.set` is never written to any log; logs show `"key": "***"`. The Web UI clears the input field and its copy of the key right after sending `key.set`. | FR-86 | Security | Inspection |
| TR-25 | UI channel protection | The WebSocket between the Web UI and the DTV Middleware shall listen on 127.0.0.1 only, shall accept only connections that present the session token generated at start and handed over by the Native Shell and that come from the Origin of the local HTTP server serving the Web UI, and shall allow one connection at a time. | FR-89 | Security | Test |

### 3.4 Architecture

| ID | Title | Requirement | Parent | Category | Verification |
|---|---|---|---|---|---|
| TR-26 | Software layers | The receiver software shall be organised in the layers Applications (Web UI), Middleware / AL (WebKitGTK runtime with Native Shell, DTV Middleware, Media Player), Platform / PAL / OS (Linux, common libraries, DTV SDK, software DEMUX, GStreamer, CA SDK) and Drivers / HAL. | FR-91 | Architecture | Inspection |
| TR-27 | Process and window | The Native Shell, the WebKitGTK runtime and the DTV Middleware shall run in one native process with one GTK window, in which the GStreamer video output is the lower layer and a transparent WebKitGTK view is the upper layer. | FR-91 | Architecture | Demonstration |
| TR-28 | Software DEMUX | The receiver shall have one software DEMUX, a separate component in Platform / PAL / OS, with a live input (a record channel that delivers all TS packets of the service, still scrambled and with their arrival time, and section filters for the PAT, the PMT and the ECM) and a playback input (video and audio PID channels that assemble PES packets and pass the H.264 and AAC elementary streams with PTS and DTS to the decoders). | FR-82 | Architecture | Test |
| TR-29 | Timeshift buffer | The Media Player shall keep the timeshift buffer in RAM as a ring buffer of whole TS packets as received (including PAT, PMT, ECM and all audio streams) that holds the last 30 minutes, has a hard limit of 2.4 GB and drops the oldest data first. | FR-27 | Architecture | Test |
| TR-30 | Buffer index | The buffer index shall record the arrival time of the packets on the monotonic clock of the receiver and the positions of the packets with `random_access_indicator` = 1; a jump to time t shall start at the last such position at or before t, and the offset from live shall be the difference of the arrival times of the end of the buffer and of the playback position. | FR-36 | Architecture | Test |
| TR-31 | Producer and consumer | The receive side shall write into the timeshift buffer without ever being blocked by playback, and the feeding thread of the Media Player shall read, descramble and push data into the playback input of the DEMUX only while the media pipeline requests data. | FR-27 | Architecture | Test |
| TR-32 | Thread model | The DTV Middleware shall process all commands, events, timers and worker results on one control thread from a single message queue; reception, feeding, the GTK main loop and blocking operations (Argon2id, REST requests) shall run on separate threads, and the timeshift buffer shall be the only resource shared between threads. | FR-87 | Architecture | Inspection |
| TR-33 | Media pipeline | The media pipeline shall be a GStreamer pipeline that receives the H.264 and AAC elementary streams from the DEMUX, decodes them with software decoders, synchronises them by their timestamps, applies the volume and renders video and audio, controlled with create, play, pause, flush and destroy, and reporting first-frame, flush-done, state-changed, underrun and error; it shall not demultiplex. Both elementary stream sources shall limit their queues by time, with the same limit (e.g. 1 s), not by bytes. | FR-50 | Architecture | Test |
| TR-34 | Audio change | When the audio language changes, the DEMUX shall switch its audio PID channel to the selected audio stream and the media pipeline shall flush only the audio branch, with the video branch running on. | FR-50 | Architecture | Test |
| TR-35 | Volume element | The volume shall be applied by the GStreamer `volume` element with the value level / 100, without changing the system mixer. | FR-41 | Architecture | Test |
| TR-36 | Combined jumps | The DTV Middleware shall add up R and F commands received within the debounce interval of 400 ms (a constant, not configurable), restart the interval with every command, clamp the running total at every command to the range between the oldest kept moment and the live programme, and then request one jump with one pipeline flush. | FR-34 | Architecture | Test |
| TR-37 | Receiver states | The receiver shall have the states IDLE, ZAPPING and PLAYING, with the PLAYING substates LIVE, PAUSED and TIMESHIFT, and an independent reception state RECEIVING, RECONNECTING or STOPPED. | FR-64 | Architecture | Inspection |

### 3.5 Interface

| ID | Title | Requirement | Parent | Category | Verification |
|---|---|---|---|---|---|
| TR-38 | Message format | Every message between the Web UI and the DTV Middleware shall be JSON with `id`, `type` and `payload`; commands shall be grouped as `session.*`, `state.*`, `service.*`, `playback.*`, `timeshift.*`, `audio.*`, `key.*`, `epg.*` and `volume.*`, and the middleware shall send one event per topic and only codes, never message texts. | FR-87 | Interface | Test |
| TR-39 | Initial state snapshot | The DTV Middleware shall answer `state.get` with a snapshot of the current state and shall enable event delivery for the connection in the same step, so that no event is delivered before the snapshot and none is lost after it; the snapshot carries `last_event_seq`, the sequence number of the last event before it, and event numbers count over the whole process. The snapshot also carries the error message still on screen (`error_code`), `show_reconnecting` and the digits of a channel number being typed (`number_entry`), so that a reconnected Web UI shows the same screen. | FR-89 | Interface | Test |
| TR-40 | One command per key press | The Web UI shall send one command for every press of a key that requests a receiver action, including key repeat, shall handle keys that only change the presentation itself, and shall contain no merging, debounce or command timing logic. | FR-65 | Interface | Inspection |
| TR-41 | User interface language | All user-facing texts shall be in English, with no language selection. | FR-61 | Interface | Inspection |

### 3.6 Environment

| ID | Title | Requirement | Parent | Category | Verification |
|---|---|---|---|---|---|
| TR-42 | Platform software | The receiver shall run on Linux with GTK 3, WebKitGTK (WebKit2 4.1) and GStreamer 1.24 or newer with the base, good, bad and libav plugin sets (application source, `h264parse`, `aacparse`, `avdec_h264`, `avdec_aac`, `volume`, `gtksink`), able to parse and decode H.264/AVC and AAC-LC elementary streams and render video and audio; Argon2id comes from `libargon2` when OpenSSL is older than 3.2. | FR-92 | Environment | Inspection |
| TR-43 | Memory | The receiver shall require at least 4 GB of system RAM. | FR-27 | Environment | Inspection |
| TR-44 | Configuration file | The configuration shall be one read-only JSON file at a fixed path that can be overridden on the command line, containing the Subscriber ID, the salt and Argon2id parameters, the REST base URL, the local HTTP/WebSocket port, the time limits and the buffer limits. | FR-93 | Environment | Test |

### 3.7 Performance

| ID | Title | Requirement | Parent | Category | Verification |
|---|---|---|---|---|---|
| TR-45 | Real-time descrambling | The CA SDK shall descramble TS packets in real time at 10 Mbit/s, so that the queue in front of it does not grow continuously. | FR-92 | Performance | Test |

### 3.8 Non-functional requirements (overview)

The non-functional requirements are the TRs and some HLRs and FRs; this table maps the usual categories to them.

| Category | Requirements |
|---|---|
| Performance | TR-04 (total bitrate), TR-45 (real-time descrambling), FR-92 (playback within the stream limits) |
| Time limits | FR-103 (channel change within 3 s), TR-17 (time limits of the phases), TR-16 (session keepalive), TR-36 (combined jumps, 400 ms) |
| Security | TR-20 to TR-25 (user key derivation, ECM processing, descrambling, descrambling check, key storage, UI channel protection) |
| Reliability and robustness | HLR-13, FR-53 to FR-60 (stream interruption, reconnect, packet loss), FR-90 (lost UI connection) |
| Resources | TR-29 (timeshift buffer, 2.4 GB), TR-43 (memory) |
| Environment and platform | HLR-22, TR-26 (software layers), TR-27 (process and window), TR-42 (platform software) |
| Portability and maintainability | HLR-22 (platform dependencies behind defined interfaces), TR-26; platform adaptation in `design/04-architecture.md`, section 7 |
| Usability | TR-41 (user interface language), message catalog (section 4), FR-62 (duration of error messages), FR-64 (keys without meaning) |
| Configurability | HLR-24, TR-44 (configuration file) |
| Error handling | TR-18 (error codes), message catalog (section 4) |

## 4. Message catalog

| Situation | Text | Where | How long |
|---|---|---|---|
| Key of invalid form (`invalid_key_format`) | Invalid key. | key dialog, red under the input field | until the next input |
| Key rejected (`key_invalid`) | Invalid key. Please try again. | key dialog, red under the input field | until the next input |
| Key verification in progress (on the ECM of a starting service) | Verifying key... (with a loading indicator) | key dialog | until the result |
| Service list not yet received | Loading services... | centre of the screen | until the list arrives |
| Service list unavailable or empty | The service list is currently unavailable. | centre of the screen | until the list arrives |
| `service_unavailable`, service removed from the list, `no_stream`, `pat_pmt_timeout`, `ecm_timeout` | The service is currently unavailable. | centre of the screen | until the next user action |
| `rtsp_setup_failed`, `pipeline_error` | The service cannot be started. | centre of the screen | until the next user action |
| `internal_error` (key could not be processed) | An internal error occurred. | key dialog, red under the input field | until the next input |
| `unexpected_pat`, `service_mismatch`, `unsupported_stream` | Invalid stream content. | centre of the screen | until the next user action |
| `descrambling_failed` | The content cannot be descrambled. | centre of the screen | until the next user action |
| Restore of the stream in progress | Reconnecting... (with a loading indicator) | centre of the screen, over the video | until success or failure |
| `reconnect_failed` | Failed to reconnect. Please try again later. | short notification while buffered content still plays; then centre of the screen | 5 s while playing from the buffer; then until the next user action |
| K during playback | Key entry is not available during playback. | short notification | 3 s |
| TV guide without data | EPG data is currently unavailable. | TV guide | while there is no data |
| Audio stream without a language tag | Unknown | language list | always |
| Command not allowed (`invalid_state`) | no message | - | - |
| Parameter out of range (`invalid_argument`), start replaced by a newer channel change (`aborted`), connection refused (`unauthorized`) | no message | - | - |

"Until the next user action" means until the user presses a key that starts an action (e.g. a channel change, opening the channel list, K).

## 5. Key map

| Key | Function |
|---|---|
| Left / Right arrow | Previous / next channel |
| Up / Down arrow | Volume up / down |
| M | Mute on / off |
| 0-9 | Channel number entry |
| Enter | Open the channel list; confirm a channel number or the highlighted choice in an open panel |
| G | TV guide |
| I | Info banner |
| A | Audio language selection |
| K | Key entry |
| P | Pause / resume |
| R | Jump 10 s back |
| F | Jump 10 s forward |
| L | Return to live |
| Esc / Backspace | Close the open panel or dialog |
| Ctrl+Q | Exit the application (handled by the Native Shell, works in every state, also in the key dialog) |

While the key dialog is open it is modal: letters and digits go into the input field, Backspace deletes the last character, Tab shows or hides the typed text, Enter confirms, Esc closes; all other keys are ignored, except Ctrl+Q, which the Native Shell handles before the page.
