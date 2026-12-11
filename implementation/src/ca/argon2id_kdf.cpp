#include "ca/argon2id_kdf.h"

#if defined(RX_KDF_OPENSSL)
#include <openssl/core_names.h>
#include <openssl/kdf.h>
#include <openssl/params.h>
#elif defined(RX_KDF_LIBARGON2)
#include <argon2.h>
#else
#error "No Argon2id backend: build with OpenSSL 3.2+ or libargon2 (see CMakeLists.txt)"
#endif

namespace rx::ca {

bool argon2id_derive(const std::uint8_t* password, std::size_t password_len,
                     const std::uint8_t* salt, std::size_t salt_len, const KdfParams& params,
                     std::uint8_t* out, std::size_t out_len) {
#if defined(RX_KDF_OPENSSL)
  // NOTE: this backend was not compiled on the development machine
  // (OpenSSL 3.0.13 there); only the libargon2 backend is tested.
  EVP_KDF* kdf = EVP_KDF_fetch(nullptr, "ARGON2ID", nullptr);
  if (kdf == nullptr) return false;
  EVP_KDF_CTX* ctx = EVP_KDF_CTX_new(kdf);
  EVP_KDF_free(kdf);
  if (ctx == nullptr) return false;
  std::uint32_t iter = params.iterations;
  std::uint32_t mem = params.memory_kib;
  std::uint32_t lanes = params.parallelism;
  std::uint32_t version = 0x13;
  OSSL_PARAM p[] = {
      OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_PASSWORD, const_cast<std::uint8_t*>(password),
                                        password_len),
      OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_SALT, const_cast<std::uint8_t*>(salt), salt_len),
      OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ITER, &iter),
      OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_MEMCOST, &mem),
      OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_LANES, &lanes),
      OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_VERSION, &version),
      OSSL_PARAM_construct_end()};
  const bool ok = EVP_KDF_derive(ctx, out, out_len, p) == 1;
  EVP_KDF_CTX_free(ctx);
  return ok;
#else
  // argon2id_hash_raw uses version 0x13 (ARGON2_VERSION_NUMBER).
  return argon2id_hash_raw(params.iterations, params.memory_kib, params.parallelism, password,
                           password_len, salt, salt_len, out, out_len) == ARGON2_OK;
#endif
}

}  // namespace rx::ca
