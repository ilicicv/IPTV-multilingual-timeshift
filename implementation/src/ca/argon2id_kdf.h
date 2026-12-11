// Argon2id (version 0x13) key derivation, internal to the CA SDK (ARCH-15, TR-20).
// Backend chosen at build time (HANDOFF.md section 7, item 2):
//   RX_KDF_OPENSSL  - OpenSSL 3.2+ EVP_KDF "ARGON2ID";
//   RX_KDF_LIBARGON2 - libargon2 (argon2id_hash_raw), for older OpenSSL.
#pragma once

#include <cstddef>
#include <cstdint>

namespace rx::ca {

struct KdfParams {
  std::uint32_t memory_kib = 19456;  // 19 MiB
  std::uint32_t iterations = 2;
  std::uint32_t parallelism = 1;
};

// Returns false when the derivation fails (e.g. memory not available).
bool argon2id_derive(const std::uint8_t* password, std::size_t password_len,
                     const std::uint8_t* salt, std::size_t salt_len, const KdfParams& params,
                     std::uint8_t* out, std::size_t out_len);

}  // namespace rx::ca
