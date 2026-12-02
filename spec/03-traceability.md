# 03 Traceability

Chain: US > HLR > FR > TR > ARCH > SC > T. One row per FR. The ARCH column lists the modules that realise the FR; the SC column lists the scenarios that cover it; the T column lists the tests that verify it.

## 1. Matrix

| US | HLR | FR | Title | TR | ARCH | SC | T |
|---|---|---|---|---|---|---|---|
| US-01 | HLR-01 | FR-01 | Key dialog at start | — | ARCH-01, ARCH-05 | SC-01 | T-01 |
| US-01 | HLR-01 | FR-02 | Masked key input | — | ARCH-01 | SC-01 | T-02 |
| US-01 | HLR-01 | FR-03 | Key form check | — | ARCH-01, ARCH-08 | SC-01 | T-03 |
| US-01 | HLR-01 | FR-04 | Key verification indication | — | ARCH-01 | SC-01 | T-04 |
| US-01 | HLR-01 | FR-05 | First service after key entry | TR-20 | ARCH-05, ARCH-08, ARCH-15 | SC-01 | T-05, T-DEMO |
| US-01 | HLR-01 | FR-06 | Key entry before the service list | — | ARCH-04, ARCH-05 | SC-01, SC-14 | T-06 |
| US-01 | HLR-01 | FR-07 | Key kept for the session | — | ARCH-05, ARCH-15 | SC-03 | T-07 |
| US-01 | HLR-01 | FR-08 | Key entry during playback | — | ARCH-01, ARCH-05 | SC-02 | T-08 |
| US-01 | HLR-01 | FR-95 | Showing the typed key | — | ARCH-01 | SC-01 | T-95 |
| US-02 | HLR-02 | FR-09 | Key rejection | TR-07, TR-21 | ARCH-01, ARCH-05, ARCH-08, ARCH-15 | SC-02 | T-09, T-DEMO |
| US-02 | HLR-02 | FR-10 | Retry after rejection | — | ARCH-05, ARCH-08 | SC-02 | T-10, T-DEMO |
| US-02 | HLR-02 | FR-11 | Closing the dialog after rejection | — | ARCH-01, ARCH-05 | SC-02 | T-11 |
| US-02 | HLR-02 | FR-96 | Reopening the dialog after rejection | — | ARCH-01, ARCH-05 | SC-02 | T-96 |
| US-03 | HLR-03 | FR-12 | Next channel | — | ARCH-04, ARCH-05 | SC-03 | T-12 |
| US-03 | HLR-03 | FR-13 | Previous channel | — | ARCH-04, ARCH-05 | SC-03 | T-13 |
| US-03 | HLR-03 | FR-14 | Wrap-around at the end of the list | — | ARCH-04, ARCH-05 | SC-03 | T-14 |
| US-03 | HLR-03 | FR-15 | Wrap-around at the start of the list | — | ARCH-04, ARCH-05 | SC-03 | T-15 |
| US-03 | HLR-03 | FR-16 | Channel change during a channel change | — | ARCH-05, ARCH-06 | SC-04 | T-16 |
| US-03 | HLR-03 | FR-103 | Channel change time | — | ARCH-05, ARCH-06, ARCH-10 | SC-03 | T-103 |
| US-04 | HLR-04 | FR-17 | Number confirmed with Enter | — | ARCH-01, ARCH-05 | SC-03 | T-17 |
| US-04 | HLR-04 | FR-18 | Number confirmed by a pause | — | ARCH-01, ARCH-05 | SC-03 | T-18 |
| US-04 | HLR-04 | FR-19 | Unknown channel number | — | ARCH-05 | SC-03 | T-19 |
| US-05 | HLR-05 | FR-20 | Opening the channel list | — | ARCH-01, ARCH-04 | SC-03 | T-20 |
| US-05 | HLR-05 | FR-21 | Selecting from the channel list | — | ARCH-01, ARCH-05 | SC-03 | T-21 |
| US-06 | HLR-06 | FR-22 | Banner after a service change | — | ARCH-01, ARCH-04, ARCH-10 | SC-01, SC-03, SC-11 | T-22 |
| US-06 | HLR-06 | FR-23 | Banner timeout | — | ARCH-01 | SC-01, SC-11 | T-23 |
| US-06 | HLR-06 | FR-24 | Missing event information | — | ARCH-01 | SC-11 | T-24 |
| US-06 | HLR-06 | FR-25 | Banner on request | — | ARCH-01 | SC-11 | T-25 |
| US-09 | HLR-07 | FR-26 | Pause | — | ARCH-05, ARCH-10, ARCH-14 | SC-06 | T-26 |
| US-09 | HLR-07 | FR-27 | Reception during pause | TR-29, TR-31, TR-43 | ARCH-11, ARCH-13 | SC-06 | T-27 |
| US-09 | HLR-07 | FR-28 | Resume | — | ARCH-05, ARCH-10 | SC-06 | T-28 |
| US-09 | HLR-07 | FR-29 | Position outside the kept content | — | ARCH-10, ARCH-11 | SC-06 | T-29 |
| US-10 | HLR-08 | FR-30 | Jump back from live | — | ARCH-05, ARCH-10, ARCH-11 | SC-07 | T-30 |
| US-10 | HLR-08 | FR-31 | Jump while behind live | — | ARCH-05, ARCH-10, ARCH-11 | SC-07 | T-31 |
| US-10 | HLR-08 | FR-32 | Forward jump at live | — | ARCH-05 | SC-07 | T-32 |
| US-10 | HLR-08 | FR-33 | Jump while paused | — | ARCH-05, ARCH-10, ARCH-11 | SC-07 | T-33 |
| US-10 | HLR-08 | FR-34 | Combined jumps | TR-36 | ARCH-05 | SC-07 | T-34 |
| US-10 | HLR-08 | FR-35 | Jump limit at the oldest content | — | ARCH-10, ARCH-11 | SC-07 | T-35 |
| US-10 | HLR-08 | FR-36 | Clean picture after a jump | TR-30 | ARCH-10, ARCH-11 | SC-07 | T-36 |
| US-10 | HLR-08 | FR-37 | Offset display while paused | — | ARCH-01, ARCH-10 | SC-06, SC-07 | T-37 |
| US-10 | HLR-08 | FR-97 | Offset display after a jump | — | ARCH-01, ARCH-10 | SC-07 | T-97 |
| US-11 | HLR-09 | FR-38 | Go live | — | ARCH-05, ARCH-10 | SC-08 | T-38 |
| US-11 | HLR-09 | FR-39 | Forward jump reaching live | — | ARCH-10 | SC-07, SC-08 | T-39 |
| US-07 | HLR-10 | FR-40 | Initial volume | — | ARCH-10, ARCH-14 | SC-01, SC-10 | T-40 |
| US-07 | HLR-10 | FR-41 | Volume change | TR-35 | ARCH-10, ARCH-14 | SC-10 | T-41 |
| US-07 | HLR-10 | FR-42 | Mute | — | ARCH-10, ARCH-14 | SC-10 | T-42 |
| US-07 | HLR-10 | FR-43 | Volume change while muted | — | ARCH-10, ARCH-14 | SC-10 | T-43 |
| US-07 | HLR-10 | FR-44 | Volume across service changes | — | ARCH-10, ARCH-14 | SC-03, SC-10 | T-44 |
| US-08 | HLR-11 | FR-45 | Opening the guide | — | ARCH-01, ARCH-04 | SC-11 | T-45 |
| US-08 | HLR-11 | FR-46 | Event details | — | ARCH-01, ARCH-04 | SC-11 | T-46 |
| US-08 | HLR-11 | FR-47 | Service selection from the guide | — | ARCH-01, ARCH-05 | SC-03, SC-11 | T-47 |
| US-08 | HLR-11 | FR-48 | Guide without data | — | ARCH-01, ARCH-04 | SC-11 | T-48 |
| US-12 | HLR-12 | FR-49 | Language list | — | ARCH-01, ARCH-07 | SC-09 | T-49 |
| US-12 | HLR-12 | FR-50 | Language change | TR-33, TR-34 | ARCH-05, ARCH-10, ARCH-13, ARCH-14 | SC-09 | T-50 |
| US-12 | HLR-12 | FR-51 | Default language | — | ARCH-05, ARCH-07 | SC-01, SC-09 | T-51 |
| US-12 | HLR-12 | FR-52 | Language preference | — | ARCH-05, ARCH-07 | SC-03, SC-09 | T-52 |
| US-12 | HLR-12 | FR-98 | Audio stream without a language tag | — | ARCH-01, ARCH-05 | SC-09 | T-98 |
| US-13 | HLR-13 | FR-53 | Interruption detection | TR-16 | ARCH-06, ARCH-12 | SC-12 | T-53 |
| US-13 | HLR-13 | FR-54 | Restore attempts | TR-19 | ARCH-05, ARCH-06 | SC-12 | T-54 |
| US-13 | HLR-13 | FR-55 | Playback from the buffer during an interruption | — | ARCH-10, ARCH-11 | SC-12 | T-55 |
| US-13 | HLR-13 | FR-56 | Reconnecting indication | — | ARCH-01, ARCH-06, ARCH-10 | SC-12 | T-56 |
| US-13 | HLR-13 | FR-57 | Restored playback state | — | ARCH-06, ARCH-10, ARCH-11 | SC-12 | T-57 |
| US-13 | HLR-13 | FR-58 | Failed restore | — | ARCH-01, ARCH-05, ARCH-06 | SC-13 | T-58 |
| US-13 | HLR-13 | FR-59 | Channel change during a restore | — | ARCH-05, ARCH-06 | SC-04 | T-59 |
| US-13 | HLR-13 | FR-60 | Loss of single packets | TR-15 | ARCH-11, ARCH-12, ARCH-13, ARCH-14 | SC-12 | T-60 |
| US-14 | HLR-14 | FR-61 | Failed service start | TR-18, TR-41 | ARCH-01, ARCH-05 | SC-05 | T-61 |
| US-14 | HLR-14 | FR-62 | Duration of error messages | — | ARCH-01 | SC-05 | T-62 |
| US-14 | HLR-14 | FR-63 | Retry by selecting again | — | ARCH-05 | SC-05 | T-63 |
| US-14 | HLR-14 | FR-64 | Keys without meaning | TR-37 | ARCH-01, ARCH-03 | SC-02, SC-06, SC-07 | T-64 |
| US-15 | HLR-15 | FR-65 | Key map | TR-40 | ARCH-01 | SC-11 | T-65 |
| US-15 | HLR-15 | FR-66 | Keys in panels | — | ARCH-01 | SC-11 | T-66 |
| US-15 | HLR-15 | FR-67 | Closing a panel | — | ARCH-01 | SC-11 | T-67 |
| — | HLR-16 | FR-68 | Service list download | TR-10 | ARCH-04 | SC-01, SC-14 | T-68 |
| — | HLR-16 | FR-69 | Failed service list download | — | ARCH-04 | SC-14 | T-69 |
| — | HLR-16 | FR-70 | No service list | — | ARCH-04, ARCH-05 | SC-14 | T-70 |
| — | HLR-16 | FR-71 | Service removed during playback | — | ARCH-04, ARCH-05 | SC-15 | T-71 |
| — | HLR-16 | FR-72 | Service identity | — | ARCH-04 | SC-03, SC-14, SC-15 | T-72 |
| — | HLR-16 | FR-73 | Invalid stream address | — | ARCH-05 | SC-05 | T-73 |
| — | HLR-17 | FR-74 | EPG download | TR-11 | ARCH-04 | SC-01, SC-14 | T-74 |
| — | HLR-17 | FR-75 | Failed EPG download | — | ARCH-04 | SC-14 | T-75 |
| — | HLR-17 | FR-76 | EPG update without restart | — | ARCH-01, ARCH-04 | SC-11, SC-14 | T-76 |
| — | HLR-18 | FR-77 | Opening the stream session | TR-12, TR-13, TR-14 | ARCH-06 | SC-03 | T-77 |
| — | HLR-18 | FR-78 | Time limits of a service start | TR-17 | ARCH-05, ARCH-06 | SC-03, SC-05 | T-78 |
| — | HLR-18 | FR-100 | Closing the stream session | — | ARCH-06 | SC-03, SC-17 | T-100 |
| — | HLR-19 | FR-79 | Requested service check | TR-01, TR-08, TR-09 | ARCH-07, ARCH-13 | SC-03, SC-05 | T-79 |
| — | HLR-19 | FR-80 | Service components | TR-05, TR-06 | ARCH-07 | SC-03, SC-05 | T-80 |
| — | HLR-19 | FR-81 | Static program information | — | ARCH-07 | SC-12 | T-81 |
| — | HLR-20 | FR-82 | Recording only after a verified key | TR-28 | ARCH-05, ARCH-13 | SC-01, SC-03 | T-82 |
| — | HLR-20 | FR-83 | Scrambled buffer | TR-22 | ARCH-11, ARCH-15 | SC-01 | T-83 |
| — | HLR-20 | FR-84 | Descrambling check | TR-23 | ARCH-05, ARCH-10, ARCH-15 | SC-05 | T-84, T-DEMO |
| — | HLR-20 | FR-85 | Deleting the buffer | — | ARCH-10, ARCH-11 | SC-03, SC-17 | T-85 |
| — | HLR-20 | FR-86 | Erasing all keys | TR-24 | ARCH-08, ARCH-15 | SC-02, SC-17 | T-86 |
| — | HLR-20 | FR-101 | Keeping the buffer on restore | — | ARCH-10, ARCH-11 | SC-12 | T-101 |
| — | HLR-20 | FR-102 | Erasing the control word on a service change | — | ARCH-08, ARCH-15 | SC-03 | T-102 |
| — | HLR-21 | FR-87 | Command acceptance and completion | TR-32, TR-38 | ARCH-03, ARCH-05 | SC-03, SC-16 | T-87 |
| — | HLR-21 | FR-88 | Rejected command | — | ARCH-03, ARCH-05 | SC-16 | T-88 |
| — | HLR-21 | FR-89 | State on connection | TR-25, TR-39 | ARCH-01, ARCH-03 | SC-01, SC-16 | T-89 |
| — | HLR-21 | FR-90 | Lost UI connection | — | ARCH-01, ARCH-03 | SC-16 | T-90 |
| — | HLR-22 | FR-91 | One window with video and user interface | TR-26, TR-27 | ARCH-02, ARCH-14 | SC-01 | T-91 |
| — | HLR-23 | FR-92 | Playback within the stream limits | TR-02, TR-03, TR-04, TR-42, TR-45 | ARCH-10, ARCH-13, ARCH-14, ARCH-15 | SC-01, SC-03 | T-92 |
| — | HLR-24 | FR-93 | Configuration at start | TR-44 | ARCH-09 | SC-01 | T-93 |
| US-15 | HLR-15 | FR-94 | Exit | — | ARCH-02, ARCH-05, ARCH-10, ARCH-15 | SC-17 | T-94 |
| US-15 | HLR-15 | FR-99 | Keys in the key dialog | — | ARCH-01 | SC-01 | T-99 |

## 2. Coverage

- User stories: 15; without an HLR: none.
- HLRs: 24; without an FR: none.
- FRs: 103; TRs: 45; every TR has a parent FR.
- FRs without a TR (75): FR-01, FR-02, FR-03, FR-04, FR-06, FR-07, FR-08, FR-10, FR-11, FR-12, FR-13, FR-14, FR-15, FR-16, FR-17, FR-18, FR-19, FR-20, FR-21, FR-22, FR-23, FR-24, FR-25, FR-26, FR-28, FR-29, FR-30, FR-31, FR-32, FR-33, FR-35, FR-37, FR-38, FR-39, FR-40, FR-42, FR-43, FR-44, FR-45, FR-46, FR-47, FR-48, FR-49, FR-51, FR-52, FR-55, FR-56, FR-57, FR-58, FR-59, FR-62, FR-63, FR-66, FR-67, FR-69, FR-70, FR-71, FR-72, FR-73, FR-75, FR-76, FR-81, FR-85, FR-88, FR-90, FR-94, FR-95, FR-96, FR-97, FR-98, FR-99, FR-100, FR-101, FR-102, FR-103. These behaviours need no separate technical requirement; they are realised and tested directly.
- ARCH: every FR is realised by at least one module (ARCH-01 to ARCH-15); the APIs and interfaces ARCH-19 to ARCH-29 define the interfaces between them.
- SC: every FR is covered by at least one scenario.
- T: every FR is verified by its own test T-xx (same number); T-DEMO is the demonstration of playback with and without the correct key.
