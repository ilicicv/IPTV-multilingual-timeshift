# ARCH-21 RTSP / RTP interface

## 1. Purpose and parties

| Party | Role |
|---|---|
| RTSP client and reconnect (ARCH-06) | RTSP client of the receiver. |
| IP input (ARCH-12) | RTP receiver. |
| Streaming server (simulated headend) | RTSP server and RTP sender. |

## 2. RTSP

| Item | Value |
|---|---|
| Version | RTSP 1.0 over TCP. |
| URL | `rtsp_url` from the service list, used unchanged. |
| Methods | OPTIONS, SETUP, PLAY, TEARDOWN; DESCRIBE is not used. |
| Success | Any 2xx status. Every request (SETUP, PLAY, OPTIONS) has a response limit of 3 s; for SETUP and PLAY another status or no response is `rtsp_setup_failed`, for OPTIONS it is a failed keepalive. |
| Session | The `Session` header of the SETUP response identifies all later requests; its `timeout` parameter sets the keepalive interval. |
| Keepalive | OPTIONS at half of the session timeout, or every 30 s when no timeout is given; two consecutive failures are a stream interruption. |
| TEARDOWN | On a channel change, on application exit (1 s, best effort) and before every restore attempt (best effort). |

Request sequence of a service start:

```
SETUP rtsp://192.168.1.10:8554/svc/101 RTSP/1.0
CSeq: 1
Transport: RTP/AVP;unicast;client_port=50000-50001
X-Subscriber-Id: 12345

RTSP/1.0 200 OK
CSeq: 1
Session: 7A3F01;timeout=60
Transport: RTP/AVP;unicast;client_port=50000-50001;server_port=6000-6001

PLAY rtsp://192.168.1.10:8554/svc/101 RTSP/1.0
CSeq: 2
Session: 7A3F01

RTSP/1.0 200 OK
CSeq: 2
Session: 7A3F01
```

| Header | Rule |
|---|---|
| `Transport` | `RTP/AVP;unicast;client_port=P-P+1`; the receiver chooses a free even port P. |
| `X-Subscriber-Id` | Subscriber ID from the configuration; only in SETUP; not secret. |
| `CSeq` | Increases by one per request. |

## 3. RTP

| Item | Value |
|---|---|
| Transport | RTP version 2 over UDP unicast to port P; RTCP is not used. |
| Payload type | 33 (MP2T), clock 90 kHz. |
| Payload | Exactly 7 TS packets (1316 bytes); a datagram with another payload size is discarded. |
| Reliability | No retransmission, no FEC. |
| Reordering | By sequence number within 100 ms; duplicates and late packets are discarded; a packet still missing after the window is lost. |
| Time limits | First RTP packet within 2 s after the PLAY response (`no_stream`); 5 s without RTP is a stream interruption. |

## 4. Restore attempt

1. TEARDOWN (best effort).
2. Wait 1 s, 2 s or 4 s (attempt 1, 2, 3).
3. SETUP and PLAY as above, then the checks of a service start (first data, PAT and PMT with the same PIDs, ECM with the same control word).
4. After the third failed attempt: `reconnect_failed`.
