// CA SDK, ARCH-15 (ARCH-24 CA SDK API, design/api/ca-sdk-api.md).
// Requirements: TR-07, TR-20, TR-21, TR-22, TR-24; FR-86 and FR-102 (key
// erasure, unit part T-86 and T-102). ECM layout: design/api/headend-interface.md
// section 6.
//
// Threads (ARCH-24 section 2, ARCH-16 rule 3): `init`, `process_ecm`,
// `clear_cw`, `reset` on the control thread; `set_seed` on a worker thread;
// `descramble` on the feeding thread. There is no lock: the caller guarantees
// the order (the worker result reaches the control thread through its message
// queue; the control word is written only before the feeding thread exists
// and erased only after it has stopped). The CA SDK starts no threads.
//
// Not in this step: the "CA interface of the DTV SDK" through which the CA SDK
// is reached, CA control (ARCH-08) and the CA_RATE log record (it needs the
// queue length in front of the CA SDK, known only to the Media Player).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include "ca/argon2id_kdf.h"

namespace rx::ca {

// ARCH-24 section 6.
enum class CaResult { CA_OK, CA_CW_CHANGED, CA_INVALID_AUTH, CA_NO_KEY, CA_INVALID_DATA, CA_ERROR };

const char* to_string(CaResult r);

constexpr std::size_t kSaltSize = 16;
constexpr std::size_t kUserKeySize = 16;   // Argon2id output
constexpr std::size_t kCwSize = 16;
constexpr std::uint16_t kCaSystemId = 0xF123;
constexpr std::uint8_t kEcmTableId = 0x80;
// 8 header bytes + crypto_period_id + nonce 12 + encrypted_cw 16 + gcm_tag 16 + CRC 4.
constexpr std::size_t kEcmSectionSize = 57;

class CaSdk {
 public:
  CaSdk() = default;
  ~CaSdk();  // overwrites the user key and the control word with zeros
  CaSdk(const CaSdk&) = delete;
  CaSdk& operator=(const CaSdk&) = delete;

  // Once at start (Configuration loader). CA_INVALID_DATA for an empty
  // subscriber ID, a salt that is not 16 bytes, or unusable Argon2id parameters.
  CaResult init(const std::string& subscriber_id, const std::uint8_t* salt, std::size_t salt_len,
                const KdfParams& params);

  // Worker thread. Derives the user key from the ASCII bytes of `seed`; does
  // not verify it. CA_ERROR before `init` or when Argon2id fails.
  CaResult set_seed(const char* seed, std::size_t seed_len);

  // Control thread. `section` is a complete ECM section (CRC already checked by
  // the DEMUX).
  CaResult process_ecm(const std::uint8_t* section, std::size_t len, std::uint16_t service_id);

  // Feeding thread. Whole 188-byte TS packets, changed in place. On
  // CA_INVALID_DATA nothing is changed.
  CaResult descramble(std::uint8_t* packets, std::size_t len);

  CaResult clear_cw();  // control word to zeros
  CaResult reset();     // user key and control word to zeros; init values kept

 private:
  friend struct CaSdkTestAccess;  // unit tests inspect the key memory (T-86, T-102)

  bool initialized_ = false;
  std::string subscriber_id_;
  std::array<std::uint8_t, kSaltSize> salt_{};
  KdfParams params_{};

  std::array<std::uint8_t, kUserKeySize> user_key_{};
  bool has_key_ = false;
  std::array<std::uint8_t, kCwSize> cw_{};
  bool has_cw_ = false;
  std::uint16_t cw_service_id_ = 0;
  int last_crypto_period_ = -1;
};

}  // namespace rx::ca
