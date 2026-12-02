# ARCH-22 DTV SDK API

## 1. Purpose and parties

The DTV SDK is the thin platform interface of the signal path. It contains the IP input (ARCH-12), the media pipeline adapter (ARCH-14, own API ARCH-23) and the CA interface (to the CA SDK, own API ARCH-24). This document covers the **IP input**. The demultiplexer is a separate component with its own API (ARCH-29).

| Party | Role |
|---|---|
| DTV Middleware (ARCH-05, ARCH-06) | Opens and closes the input; receives stream activity. |
| IP input (ARCH-12) | Receives RTP, reorders, removes the RTP header and feeds the live input of the DEMUX. |
| Software DEMUX (ARCH-13) | Receives the TS packet groups (`live_push`, ARCH-29). |

## 2. Binding

- In-process function calls on the **control thread**.
- Reception and reordering run on the **receive thread**; the packet groups are passed to `live_push` of the DEMUX on the same thread.
- Stream activity and socket errors are delivered as events into the message queue of the control thread.
- The IP input holds no session timers and no stream state; it reports only explicit socket errors.

## 3. Operations

| Operation | Parameters | Result | Thread |
|---|---|---|---|
| `input_open` | `rtp_port` (even UDP port P chosen by the DTV Middleware; P+1 is reserved for RTCP and not used) | `ok`, `socket_error` | control |
| `input_close` | — | `ok` | control |

## 4. Behaviour

| Rule | Behaviour |
|---|---|
| RTP validation | Version 2 and payload type 33; other datagrams are discarded. |
| Payload | Exactly 7 TS packets (1316 bytes, every packet starting with the sync byte 0x47); a datagram with another payload size or a missing sync byte is discarded. |
| Reordering | By sequence number within a 100 ms window; duplicates and packets that arrive after the window are discarded. |
| Loss | A packet still missing when the window expires is lost: the current packet group ends and the next group carries the discontinuity flag. |
| Output | Packet groups in sequence order with their arrival time on the monotonic clock, passed to `live_push` of the DEMUX. |
| Stream activity | Posts `first-data` for the first packet group after `input_open`, then `stream-activity` at most every 500 ms while groups arrive. |

## 5. Events

| Event | When | Content |
|---|---|---|
| `first-data` | First packet group after `input_open`. | arrival time |
| `stream-activity` | Packet groups keep arriving (at most every 500 ms). | arrival time of the last group |
| `socket-error` | Opening the UDP port or receiving fails. | detail |

## 6. Ordering rules

1. `input_open` is called after the RTSP SETUP response has been received and before PLAY.
2. The DTV Middleware measures all time limits from `first-data` and `stream-activity` (2 s for the first data after PLAY, 5 s without activity = stream interruption).
3. On a channel change `input_close` is called before the input of the new service is opened.

## 7. Result codes

| Code | Meaning |
|---|---|
| `ok` | Done. |
| `socket_error` | The UDP port could not be opened or reception failed. |
