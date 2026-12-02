# ARCH-26 Headend interface

## 1. Purpose and parties

This document defines everything the simulated headend must do so that the receiver works and can be tested. The headend is outside the receiver; a real headend with the same interface can replace it.

| Party | Role |
|---|---|
| Simulated headend | OTT middleware REST server and streaming server (RTSP + RTP). |
| Receiver | Client. |

## 2. Subscriber provisioning

| Item | Rule |
|---|---|
| Subscriber | Identified by the Subscriber ID (e.g. `12345`), which the receiver sends in `X-Subscriber-Id`. |
| Seed | 16 characters from A-Z, a-z, 0-9, assigned by the operator and given to the user. |
| Salt and KDF | Per-subscriber 16-byte salt; Argon2id, version 0x13, memory 19 MiB, 2 iterations, parallelism 1, output 16 bytes. The same values are in the receiver configuration. |
| User key | Argon2id(seed, salt); used only to encrypt the ECMs for this subscriber. |

## 3. REST server

As defined in the REST API (ARCH-20): `GET /services` and `GET /epg?date=YYYY-MM-DD`; the EPG of a date includes the events that overlap it.

## 4. Streaming server

As defined in the RTSP / RTP interface (ARCH-21). In addition:

| Item | Rule |
|---|---|
| SETUP | Accepts a known Subscriber ID; answers with a `Session` header with `timeout`. |
| PLAY | Starts sending RTP to the client port of the SETUP. |
| TEARDOWN | Stops sending and ends the session. |

## 5. Transport stream

| Item | Rule |
|---|---|
| Services | One service per stream. |
| Video | H.264/AVC, up to 1920 x 1080, 30 fps, 8 Mbit/s; GOP at most 1 s; `random_access_indicator` = 1 on the first TS packet of every IDR frame. |
| Audio | AAC-LC (ADTS), up to 192 kbit/s per stream; one or more audio PIDs, each with an `ISO_639_language_descriptor`. |
| Total bitrate | Up to 10 Mbit/s, including all audio PIDs, PSI and ECM. |
| PAT | One program; `program_number` = `service_id` of the service list. |
| PMT | Video `stream_type` 0x1B, audio `stream_type` 0x0F; program-level CA descriptor (tag 0x09) with CA_system_ID 0xF123, CA_PID = ECM PID, no private data. Static for the whole stream. |
| Repetition | PAT, PMT and ECM every 500 ms. |
| Sections | PAT, PMT and ECM are each one section (`section_number` = `last_section_number` = 0) with a valid CRC32. |

## 6. ECM

The ECM is a long-form private section on the ECM PID:

| Field | Size | Value |
|---|---|---|
| `table_id` | 8 bits | 0x80 |
| `section_syntax_indicator` | 1 bit | 1 |
| `private_indicator` | 1 bit | 0 |
| reserved | 2 bits | 11 |
| `section_length` | 12 bits | length of the rest of the section |
| `table_id_extension` | 16 bits | `service_id` |
| reserved, `version_number`, `current_next_indicator` | 8 bits | 11, 0, 1 |
| `section_number`, `last_section_number` | 8 + 8 bits | 0, 0 |
| `crypto_period_id` | 8 bits | 0 (constant in the MVP) |
| `nonce` | 12 bytes | random, unique for every encryption under the same user key |
| `encrypted_cw` | 16 bytes | AES-128-GCM ciphertext of the 16-byte control word |
| `gcm_tag` | 16 bytes | GCM authentication tag |
| `CRC_32` | 32 bits | MPEG-2 CRC32 of the section |

| Item | Rule |
|---|---|
| Encryption | AES-128-GCM with the user key of the subscriber and `nonce`. |
| AAD | CA_system_ID (2 bytes, 0xF123) followed by `service_id` (2 bytes) and `crypto_period_id` (1 byte), big-endian. |
| Control word | One random 16-byte control word per service for the whole stream; not rotated, and the same after a restart of the stream of the service (e.g. after a stream interruption). |
| Repetition | The same ECM (same nonce and ciphertext) every 500 ms. |

## 7. Scrambling

| Item | Rule |
|---|---|
| What | The payload of every video and audio TS packet; the TS header, the adaptation field, the PAT, the PMT and the ECM stay clear. |
| Algorithm | AES-128-CBC following the DVB-CISSA approach: control word as key, fixed IV 00112233445566778899AABBCCDDEEFF restarted in every packet, full 16-byte blocks of the payload; the remaining bytes (fewer than 16) stay clear. |
| Marking | Scrambled packets have `transport_scrambling_control` = 10. |

## 8. Test scenarios

The simulator must be able to produce, selected by its own configuration:

| Scenario | Behaviour |
|---|---|
| Normal service | As above. |
| Correct and wrong key | The user key is derived from the seed of the subscriber; entering another seed at the receiver gives a wrong key. |
| Service change | Several services with different streams and audio languages. |
| Stream interruption | Stop sending RTP for a set time (shorter and longer than the restore attempts); restart the stream with another control word. |
| Packet loss | Drop single RTP packets. |
| Slow or failing RTSP | Delay or refuse SETUP or PLAY; leave OPTIONS (keepalive) unanswered. |
| Missing tables | Stream without PAT/PMT, without ECM, or with a PAT that has two programs or a wrong `program_number`. |
| Wrong content | PMT without video or audio, or with another CA_system_ID; ECM with a wrong tag; content scrambled with a different control word; a video stream the decoder cannot decode; a PMT with a new `version_number` and an added audio stream during playback. |
| REST failures | Service list or EPG unavailable, empty, invalid or delayed; a service removed from the list; a channel number given to another `service_id`; a service with an empty `rtsp_url`. |
