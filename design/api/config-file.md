# ARCH-27 Configuration file format

## 1. Purpose and parties

| Party | Role |
|---|---|
| Configuration loader (ARCH-09) | Reads and validates the file at start and passes the values to the modules (provisioning data to the CA SDK through `init`). |
| Operator or test set-up | Provides the file. |

## 2. Binding

| Item | Rule |
|---|---|
| Format | One JSON object, UTF-8. |
| Location | Fixed default path `/etc/iptv-receiver/config.json`; overridden with the command line option `--config <path>`. |
| Access | Read-only; read once at start. The receiver never writes it. |
| Errors | Missing file, invalid JSON, missing mandatory field, value outside its allowed range (section 4), provisioning data rejected by the CA SDK, or local HTTP port in use: the error is written to the log and the standard error output and the application does not start. |
| Content | No user preferences (audio language, volume) and no keys. |

## 3. Fields

| Field | Type | Mandatory | Default | Rule |
|---|---|---|---|---|
| `subscriber_id` | string | yes | — | Non-empty; sent in `X-Subscriber-Id`. |
| `kdf.salt_hex` | string | yes | — | 32 hexadecimal characters (16 bytes). |
| `kdf.memory_kib` | integer | no | 19456 | Argon2id memory. |
| `kdf.iterations` | integer | no | 2 | Argon2id iterations. |
| `kdf.parallelism` | integer | no | 1 | Argon2id parallelism. |
| `rest_base_url` | string | yes | — | `http://` URL of the OTT middleware REST server. |
| `http_port` | integer | no | 8080 | Local port of the HTTP server and WebSocket (127.0.0.1). |
| `timeouts.rtsp_response_s` | number | no | 3 | Per RTSP request (SETUP, PLAY, OPTIONS). |
| `timeouts.first_rtp_s` | number | no | 2 | After the PLAY response. |
| `timeouts.pat_pmt_s` | number | no | 2 | After the first RTP packet. |
| `timeouts.ecm_s` | number | no | 2 | After the PMT. |
| `timeouts.descrambling_check_s` | number | no | 2 | After the key verification. |
| `timeouts.interruption_s` | number | no | 5 | Without RTP. |
| `timeouts.teardown_s` | number | no | 1 | At exit. |
| `timeouts.keepalive_default_s` | number | no | 60 | Session timeout when the server gives none. |
| `timeouts.number_entry_s` | number | no | 2 | Channel number entry. |
| `timeouts.rest_request_s` | number | no | 10 | Per REST request. |
| `buffer.duration_s` | integer | no | 1800 | Timeshift buffer length. |
| `buffer.max_bytes` | integer | no | 2400000000 | Hard limit of the buffer. |
| `test.buffer_dump_path` | string | no | — | **Test build only** (rejected as unknown in the production build): file to which the Media Player writes the start of the timeshift buffer exactly as stored (test T-83). |
| `test.buffer_dump_s` | integer | no | 10 | **Test build only:** seconds of buffer content written to `test.buffer_dump_path`. |

## 4. Allowed ranges

| Field | Allowed values |
|---|---|
| `subscriber_id` | 1 to 32 characters A-Z, a-z, 0-9 |
| `kdf.salt_hex` | exactly 32 hexadecimal characters |
| `kdf.memory_kib`, `kdf.iterations`, `kdf.parallelism` | only 19456, 2 and 1 (must match the headend) |
| `rest_base_url` | `http://` URL |
| `http_port` | 1024 to 65535 |
| `timeouts.*_s` | 0.5 to 30 s, except `keepalive_default_s` 10 to 300 s and `rest_request_s` 1 to 60 s |
| `buffer.duration_s` | 60 to 1800 |
| `buffer.max_bytes` | 100000000 to 2400000000 |
| `test.buffer_dump_s` | 1 to 60 (test build only) |

## 5. Example

```json
{
  "subscriber_id": "12345",
  "kdf": { "salt_hex": "8f1c2a7d9e3b4c5a6f708192a3b4c5d6" },
  "rest_base_url": "http://192.168.1.10:8080",
  "http_port": 8080,
  "timeouts": { "rtsp_response_s": 3, "first_rtp_s": 2, "pat_pmt_s": 2, "ecm_s": 2 }
}
```
