# ARCH-24 CA SDK API

## 1. Purpose and parties

The CA SDK holds the user key and the control word and performs all cryptography of the ECM-lite model. It knows nothing about the UI, RTSP, the timeshift buffer or GStreamer.

| Party | Role |
|---|---|
| DTV Middleware, Configuration loader (ARCH-09) | `init` at start. |
| DTV Middleware, CA control (ARCH-08) | `set_seed`, `process_ecm`, `clear_cw`, `reset`. |
| Media Player (ARCH-10) | `descramble`. |
| CA SDK (ARCH-15) | Callee; reached through the CA interface of the DTV SDK. |

## 2. Binding

- In-process function calls; every operation returns one result code.
- `set_seed` runs on a **worker thread** (Argon2id takes tens of milliseconds); `init`, `process_ecm`, `clear_cw` and `reset` run on the **control thread**; `descramble` runs on the **feeding thread**.
- The control word is shared between the control thread and the feeding thread without a lock, only by ordering: `process_ecm` writes it only when none is cached (before the Media Player and its feeding thread are started); during a restore it only compares; `clear_cw` and `reset` are called only after the feeding thread has stopped (`04-architecture.md`, section 4, rule 3).

## 3. Operations

| Operation | Parameters | Results | Thread |
|---|---|---|---|
| `init` | `subscriber_id`; `salt` (16 bytes); Argon2id parameters: memory 19 MiB (19456 KiB), iterations 2, parallelism 1, output 16 bytes | `CA_OK`, `CA_INVALID_DATA` | control |
| `set_seed` | `seed`: the typed key, 16 ASCII characters (the form is checked before by CA control) | `CA_OK`, `CA_ERROR` | worker |
| `process_ecm` | `section`: complete ECM section; `service_id` | `CA_OK` (control word cached, or equal to the cached one), `CA_CW_CHANGED`, `CA_INVALID_AUTH`, `CA_INVALID_DATA`, `CA_NO_KEY` | control |
| `descramble` | one or more TS packets (188 bytes each), changed in place | `CA_OK`, `CA_NO_KEY` (no control word), `CA_INVALID_DATA` (not whole TS packets) | feeding |
| `clear_cw` | — | `CA_OK` | control |
| `reset` | — | `CA_OK` | control |

### 3.1 Behaviour

| Operation | Behaviour |
|---|---|
| `set_seed` | Derives the 128-bit user key with Argon2id (version 0x13) from the ASCII bytes of the seed and the salt; overwrites its copy of the seed with zeros; does not verify the key. |
| `process_ecm` | Parses the ECM (layout in the headend interface, ARCH-26); decrypts the control word with AES-128-GCM, the user key, the nonce of the ECM and the AAD; on a successful authentication caches the 16-byte control word for the service. A malformed ECM gives `CA_INVALID_DATA`; a failed authentication gives `CA_INVALID_AUTH`. When a control word is already cached for the service (restore attempt), the decrypted control word is compared with it: equal gives `CA_OK`, different gives `CA_CW_CHANGED` and the cached control word is kept. |
| `descramble` | For every packet with `transport_scrambling_control` 10 or 11: AES-128-CBC with the control word and the fixed IV 00112233445566778899AABBCCDDEEFF, restarted in every packet, over the full 16-byte blocks of the payload after the TS header and adaptation field; the remaining bytes stay as they are; `transport_scrambling_control` is set to 00. Packets with 00 are left unchanged. |
| `clear_cw` | Overwrites the control word with zeros. |
| `reset` | Overwrites the user key and the control word with zeros. The values of `init` (Subscriber ID, salt, Argon2id parameters) are kept: `init` is called only once at start, and `set_seed` can be called again after `reset` (retry after `key_invalid`). |

## 4. Events

None. All results are returned by the operations.

## 5. Ordering rules

1. `init` once at start, before any other operation.
2. `set_seed` before the first `process_ecm`; `process_ecm` with `CA_OK` before the first `descramble` of a service.
3. On a channel change: `close` of the Media Player, then `clear_cw`, then `process_ecm` for the new service.
4. On `CA_INVALID_AUTH` and at exit: `reset`.
5. The user key and the control word are never written to files, logs or the timeshift buffer and never leave the CA SDK.

## 6. Result codes

| Code | Meaning |
|---|---|
| `CA_OK` | Success. |
| `CA_INVALID_AUTH` | The GCM authentication of the ECM failed (wrong key). |
| `CA_NO_KEY` | The user key or the control word is not available. |
| `CA_INVALID_DATA` | Malformed input (ECM, TS packets, `init` parameters). |
| `CA_CW_CHANGED` | The ECM gives another control word than the cached one (restore attempt). |
| `CA_ERROR` | Internal error (e.g. memory for Argon2id not available). |
