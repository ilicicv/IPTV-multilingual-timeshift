# ARCH-20 REST API

## 1. Purpose and parties

| Party | Role |
|---|---|
| Service and EPG manager (ARCH-04) | Client. |
| OTT middleware REST server (part of the simulated headend) | Server; the only source of the service list and the EPG. |

## 2. Binding

| Item | Value |
|---|---|
| Base URL | `rest_base_url` from the configuration. |
| Protocol | HTTP/1.1, `GET`, response `Content-Type: application/json; charset=utf-8`. |
| Threads | Requests run on worker threads; the result is posted to the control thread. |
| Request timeout | `rest_request_s` from the configuration (default 10 s). |
| Subscriber | Not sent; the same URL serves every subscriber. |

## 3. Operations

### 3.1 `GET /services`

Returns the service list as a JSON array in channel list order.

| Field | Type | Rule |
|---|---|---|
| `service_id` | integer | Unique; equal to the `program_number` of the stream. |
| `number` | integer | Channel number shown to the user. |
| `name` | string | Service name. |
| `rtsp_url` | string | Complete RTSP URL, used unchanged. |

```json
[
  { "service_id": 101, "number": 1, "name": "News One", "rtsp_url": "rtsp://192.168.1.10:8554/svc/101" },
  { "service_id": 102, "number": 2, "name": "Sport Two", "rtsp_url": "rtsp://192.168.1.10:8554/svc/102" }
]
```

### 3.2 `GET /epg?date=YYYY-MM-DD`

Returns, as a JSON array, the events of all services that start on the given date or overlap it (an event across midnight is returned for both days). The date is computed in the local time zone of the receiver.

| Field | Type | Rule |
|---|---|---|
| `service_id` | integer | Service of the event. |
| `title` | string | Event title. |
| `start` | string | ISO 8601 date and time with time zone offset. |
| `duration_s` | integer | Duration in seconds. |
| `description` | string | Event description. |

```json
[
  { "service_id": 101, "title": "Evening News", "start": "2026-12-01T19:00:00+01:00", "duration_s": 1800, "description": "Daily news." }
]
```

## 4. Client rules

| Situation | Behaviour |
|---|---|
| Schedule | At start and at midnight local time: `/services`, and `/epg` for the current and the next day. The guide shows the current day; the info banner may use the next event from the next day. |
| Success | HTTP 200 with a valid JSON array; the new data replaces the old data. |
| Failure | Any other status, timeout, connection error or invalid JSON; the old data is kept and the request is retried after 1 minute and then every 5 minutes. An empty service list counts as a failure. |
| Invalid entries | An entry without a mandatory field or with a wrong type is ignored and logged; a service with a missing or invalid `rtsp_url` is kept and gives `service_unavailable` when it is selected. A duplicate `service_id` keeps the first entry. |
| Time zone | Event times are converted to the local time zone of the receiver. |
