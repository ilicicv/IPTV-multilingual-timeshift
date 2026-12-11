#include "ca/ca_sdk.h"

#include <algorithm>

#include <openssl/crypto.h>
#include <openssl/evp.h>

#include "common/log.h"

namespace rx::ca {
namespace {

constexpr std::size_t kTsPacketSize = 188;
constexpr std::size_t kNonceSize = 12;
constexpr std::size_t kTagSize = 16;
constexpr std::uint8_t kCbcIv[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
                                     0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};

// ECM field offsets (headend-interface.md section 6).
constexpr std::size_t kOffCryptoPeriod = 8;
constexpr std::size_t kOffNonce = 9;
constexpr std::size_t kOffCw = kOffNonce + kNonceSize;  // 21
constexpr std::size_t kOffTag = kOffCw + kCwSize;       // 37

// ARCH-28: CA CA_OP op=<op> result=<code>, every operation except descramble.
CaResult logged(const char* op, CaResult r) {
  rx::log::write("CA", "CA_OP", {{"op", op}, {"result", to_string(r)}});
  return r;
}

// Payload offset of a TS packet, or 0 when the packet has no payload.
// Returns false when the adaptation field points beyond the packet.
bool payload_offset(const std::uint8_t* p, std::size_t& offset) {
  const unsigned afc = (p[3] >> 4) & 0x03;
  if (afc == 0x0 || afc == 0x2) {
    offset = 0;
    return true;
  }
  offset = 4;
  if (afc == 0x3) offset += 1 + static_cast<std::size_t>(p[4]);
  return offset <= kTsPacketSize;
}

// AES-128-GCM decryption of the control word. Returns false on failed
// authentication.
bool gcm_decrypt(const std::uint8_t* key, const std::uint8_t* nonce, const std::uint8_t* aad,
                 int aad_len, const std::uint8_t* ct, const std::uint8_t* tag, std::uint8_t* pt,
                 bool& internal_error) {
  internal_error = false;
  EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
  if (ctx == nullptr) {
    internal_error = true;
    return false;
  }
  int len = 0;
  bool ok = EVP_DecryptInit_ex(ctx, EVP_aes_128_gcm(), nullptr, nullptr, nullptr) == 1 &&
            EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(kNonceSize), nullptr) == 1 &&
            EVP_DecryptInit_ex(ctx, nullptr, nullptr, key, nonce) == 1 &&
            EVP_DecryptUpdate(ctx, nullptr, &len, aad, aad_len) == 1 &&
            EVP_DecryptUpdate(ctx, pt, &len, ct, static_cast<int>(kCwSize)) == 1 &&
            EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, static_cast<int>(kTagSize),
                                const_cast<std::uint8_t*>(tag)) == 1;
  if (!ok) {
    internal_error = true;
  } else {
    ok = EVP_DecryptFinal_ex(ctx, pt + len, &len) == 1;  // tag check
  }
  EVP_CIPHER_CTX_free(ctx);  // also erases the key schedule
  return ok;
}

}  // namespace

const char* to_string(CaResult r) {
  switch (r) {
    case CaResult::CA_OK: return "CA_OK";
    case CaResult::CA_CW_CHANGED: return "CA_CW_CHANGED";
    case CaResult::CA_INVALID_AUTH: return "CA_INVALID_AUTH";
    case CaResult::CA_NO_KEY: return "CA_NO_KEY";
    case CaResult::CA_INVALID_DATA: return "CA_INVALID_DATA";
    case CaResult::CA_ERROR: return "CA_ERROR";
  }
  return "?";
}

CaSdk::~CaSdk() {
  OPENSSL_cleanse(user_key_.data(), user_key_.size());
  OPENSSL_cleanse(cw_.data(), cw_.size());
}

CaResult CaSdk::init(const std::string& subscriber_id, const std::uint8_t* salt,
                     std::size_t salt_len, const KdfParams& params) {
  // Argon2 minimums: at least 1 iteration and lane, memory >= 8 KiB per lane.
  if (subscriber_id.empty() || salt == nullptr || salt_len != kSaltSize || params.iterations < 1 ||
      params.parallelism < 1 || params.memory_kib < 8u * params.parallelism) {
    return logged("init", CaResult::CA_INVALID_DATA);
  }
  // `init` is called once at start (HANDOFF.md rule 18); a second call
  // replaces the values (DECISIONS.md D-09).
  subscriber_id_ = subscriber_id;
  std::copy(salt, salt + kSaltSize, salt_.begin());
  params_ = params;
  initialized_ = true;
  return logged("init", CaResult::CA_OK);
}

CaResult CaSdk::set_seed(const char* seed, std::size_t seed_len) {
  if (!initialized_ || seed == nullptr) return logged("set_seed", CaResult::CA_ERROR);

  // Own copy of the seed, overwritten with zeros after the derivation.
  std::string copy(seed, seed_len);
  std::array<std::uint8_t, kUserKeySize> key{};
  const bool ok = argon2id_derive(reinterpret_cast<const std::uint8_t*>(copy.data()), copy.size(),
                                  salt_.data(), salt_.size(), params_, key.data(), key.size());
  OPENSSL_cleanse(copy.data(), copy.size());

  if (!ok) {
    OPENSSL_cleanse(key.data(), key.size());
    OPENSSL_cleanse(user_key_.data(), user_key_.size());
    has_key_ = false;
    return logged("set_seed", CaResult::CA_ERROR);
  }
  user_key_ = key;
  OPENSSL_cleanse(key.data(), key.size());
  has_key_ = true;
  return logged("set_seed", CaResult::CA_OK);
}

CaResult CaSdk::process_ecm(const std::uint8_t* s, std::size_t len, std::uint16_t service_id) {
  if (!has_key_) return logged("process_ecm", CaResult::CA_NO_KEY);

  // Layout of headend-interface.md section 6. The CRC was checked by the DEMUX.
  if (s == nullptr || len != kEcmSectionSize || s[0] != kEcmTableId || (s[1] & 0x80) == 0 ||
      3u + (static_cast<std::size_t>(s[1] & 0x0F) << 8 | s[2]) != len ||
      static_cast<std::uint16_t>((s[3] << 8) | s[4]) != service_id || (s[5] & 0x01) == 0 ||
      s[6] != 0 || s[7] != 0) {
    return logged("process_ecm", CaResult::CA_INVALID_DATA);
  }
  // A control word cached for another service means the caller skipped
  // `clear_cw` (ARCH-24 section 5 rule 3): refused as invalid input (DECISIONS.md D-07).
  if (has_cw_ && cw_service_id_ != service_id) return logged("process_ecm", CaResult::CA_INVALID_DATA);

  // AAD: CA_system_ID (2), service_id (2), crypto_period_id (1), big-endian.
  const std::uint8_t aad[5] = {static_cast<std::uint8_t>(kCaSystemId >> 8),
                               static_cast<std::uint8_t>(kCaSystemId & 0xFF),
                               static_cast<std::uint8_t>(service_id >> 8),
                               static_cast<std::uint8_t>(service_id & 0xFF), s[kOffCryptoPeriod]};

  std::array<std::uint8_t, kCwSize + 16> pt{};  // room for GCM final (writes nothing)
  bool internal_error = false;
  const bool ok = gcm_decrypt(user_key_.data(), s + kOffNonce, aad, sizeof aad, s + kOffCw,
                              s + kOffTag, pt.data(), internal_error);
  if (!ok) {
    OPENSSL_cleanse(pt.data(), pt.size());
    // An OpenSSL failure is not an ECM result of ARCH-24 (CA_ERROR is defined
    // for set_seed only): reported as CA_INVALID_DATA (DECISIONS.md D-08).
    return logged("process_ecm", internal_error ? CaResult::CA_INVALID_DATA : CaResult::CA_INVALID_AUTH);
  }

  // Only the CA SDK knows the ECM layout (HANDOFF.md rule 9): a change of the
  // crypto_period_id is logged here and otherwise ignored (ARCH-08).
  const int cp = s[kOffCryptoPeriod];
  if (has_cw_ && last_crypto_period_ >= 0 && cp != last_crypto_period_)
    rx::log::write("CA", "CRYPTO_PERIOD", {{"from", std::to_string(last_crypto_period_)}, {"to", std::to_string(cp)}});
  last_crypto_period_ = cp;

  CaResult r = CaResult::CA_OK;
  if (has_cw_) {
    // Restore attempt: compare only; the cached control word is kept.
    if (CRYPTO_memcmp(pt.data(), cw_.data(), kCwSize) != 0) r = CaResult::CA_CW_CHANGED;
  } else {
    std::copy(pt.begin(), pt.begin() + kCwSize, cw_.begin());
    has_cw_ = true;
    cw_service_id_ = service_id;
  }
  OPENSSL_cleanse(pt.data(), pt.size());
  return logged("process_ecm", r);
}

CaResult CaSdk::descramble(std::uint8_t* packets, std::size_t len) {
  if (packets == nullptr || len == 0 || len % kTsPacketSize != 0) return CaResult::CA_INVALID_DATA;
  // Check every packet first, so that nothing is changed on CA_INVALID_DATA.
  for (std::size_t off = 0; off < len; off += kTsPacketSize) {
    std::size_t po = 0;
    if (packets[off] != 0x47 || !payload_offset(packets + off, po)) return CaResult::CA_INVALID_DATA;
  }
  if (!has_cw_) return CaResult::CA_NO_KEY;

  EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
  if (ctx == nullptr) return CaResult::CA_INVALID_DATA;  // no CA_ERROR for descramble in ARCH-24 (D-08)
  bool ok = EVP_DecryptInit_ex(ctx, EVP_aes_128_cbc(), nullptr, cw_.data(), kCbcIv) == 1 &&
            EVP_CIPHER_CTX_set_padding(ctx, 0) == 1;

  for (std::size_t off = 0; ok && off < len; off += kTsPacketSize) {
    std::uint8_t* p = packets + off;
    const unsigned tsc = (p[3] >> 6) & 0x03;
    if (tsc != 0x2 && tsc != 0x3) continue;  // 00 passes unchanged (01 is reserved: unchanged too)
    std::size_t po = 0;
    payload_offset(p, po);
    if (po != 0) {
      const std::size_t blocks = (kTsPacketSize - po) / 16 * 16;  // remainder < 16 stays clear
      if (blocks > 0) {
        int out = 0;
        // Restart CBC with the fixed IV in every packet; in-place is allowed by EVP.
        ok = EVP_DecryptInit_ex(ctx, nullptr, nullptr, nullptr, kCbcIv) == 1 &&
             EVP_DecryptUpdate(ctx, p + po, &out, p + po, static_cast<int>(blocks)) == 1 &&
             static_cast<std::size_t>(out) == blocks;
      }
    }
    p[3] = static_cast<std::uint8_t>(p[3] & 0x3F);  // transport_scrambling_control = 00
  }
  EVP_CIPHER_CTX_free(ctx);  // also erases the key schedule
  return ok ? CaResult::CA_OK : CaResult::CA_INVALID_DATA;
}

CaResult CaSdk::clear_cw() {
  OPENSSL_cleanse(cw_.data(), cw_.size());
  has_cw_ = false;
  last_crypto_period_ = -1;
  cw_service_id_ = 0;
  return logged("clear_cw", CaResult::CA_OK);
}

CaResult CaSdk::reset() {
  OPENSSL_cleanse(user_key_.data(), user_key_.size());
  has_key_ = false;
  OPENSSL_cleanse(cw_.data(), cw_.size());
  has_cw_ = false;
  last_crypto_period_ = -1;
  cw_service_id_ = 0;
  return logged("reset", CaResult::CA_OK);
}

}  // namespace rx::ca
