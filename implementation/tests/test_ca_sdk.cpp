// Unit tests: CA SDK (ARCH-15, ARCH-24). TR-07, TR-20, TR-21, TR-22, TR-24
// (log part), T-86 and T-102 (memory inspection).
#include <openssl/evp.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <vector>

#include "ca/argon2id_kdf.h"
#include "ca/ca_sdk.h"
#include "check.h"
#include "common/log.h"

namespace rx::ca {
// Read access to the key memory for T-86 and T-102.
struct CaSdkTestAccess {
  static const std::array<std::uint8_t, kUserKeySize>& user_key(const CaSdk& c) { return c.user_key_; }
  static const std::array<std::uint8_t, kCwSize>& cw(const CaSdk& c) { return c.cw_; }
};
}  // namespace rx::ca

using namespace rx::ca;
using Bytes = std::vector<std::uint8_t>;

namespace {

Bytes from_hex(const std::string& h) {
  Bytes b;
  for (std::size_t i = 0; i + 1 < h.size(); i += 2) b.push_back(static_cast<std::uint8_t>(std::stoul(h.substr(i, 2), nullptr, 16)));
  return b;
}

bool all_zero(const std::uint8_t* p, std::size_t n) {
  return std::all_of(p, p + n, [](std::uint8_t b) { return b == 0; });
}

// Test environment (07-test-spec.md section 1; config-file.md example salt).
const std::string kSubscriber = "12345";
const char* kSeedOk = "Ab3dEf6hIj9kLm2n";
const char* kSeedWrong = "Zz9yXx8wVv7uTt6s";
const Bytes kSalt = from_hex("8f1c2a7d9e3b4c5a6f708192a3b4c5d6");
const Bytes kCw = from_hex("2b7e151628aed2a6abf7158809cf4f3c");  // CW of the CBC vectors
constexpr std::uint16_t kSid = 101;

std::vector<std::string> g_log;

Bytes user_key_for(const char* seed) {
  Bytes k(kUserKeySize);
  CHECK(argon2id_derive(reinterpret_cast<const std::uint8_t*>(seed), std::strlen(seed), kSalt.data(),
                        kSalt.size(), KdfParams{}, k.data(), k.size()));
  return k;
}

struct EcmOptions {
  std::uint8_t crypto_period_id = 0;
  std::uint8_t aad_crypto_period_id = 0;  // to build a wrong AAD
  int aad_service_id = -1;  // -1: the service_id of the ECM
};

// ECM as the headend builds it (headend-interface.md section 6), encrypted here
// with OpenSSL. CRC_32 is not checked by the CA SDK and is left at zero.
Bytes make_ecm(const Bytes& user_key, const Bytes& cw, std::uint16_t sid, EcmOptions o = {}) {
  Bytes s = {0x80, 0xB0, 54, static_cast<std::uint8_t>(sid >> 8), static_cast<std::uint8_t>(sid & 0xFF),
             0xC1, 0x00, 0x00, o.crypto_period_id};
  Bytes nonce(12);
  for (std::size_t i = 0; i < nonce.size(); ++i) nonce[i] = static_cast<std::uint8_t>(0xA0 + i);
  s.insert(s.end(), nonce.begin(), nonce.end());
  const std::uint16_t aad_sid = o.aad_service_id < 0 ? sid : static_cast<std::uint16_t>(o.aad_service_id);
  const std::uint8_t aad[5] = {0xF1, 0x23, static_cast<std::uint8_t>(aad_sid >> 8),
                               static_cast<std::uint8_t>(aad_sid & 0xFF), o.aad_crypto_period_id};
  Bytes ct(16), tag(16);
  EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
  int len = 0;
  EVP_EncryptInit_ex(ctx, EVP_aes_128_gcm(), nullptr, nullptr, nullptr);
  EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr);
  EVP_EncryptInit_ex(ctx, nullptr, nullptr, user_key.data(), nonce.data());
  EVP_EncryptUpdate(ctx, nullptr, &len, aad, 5);
  EVP_EncryptUpdate(ctx, ct.data(), &len, cw.data(), 16);
  EVP_EncryptFinal_ex(ctx, ct.data() + len, &len);
  EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, tag.data());
  EVP_CIPHER_CTX_free(ctx);
  s.insert(s.end(), ct.begin(), ct.end());
  s.insert(s.end(), tag.begin(), tag.end());
  s.insert(s.end(), 4, 0x00);
  CHECK(s.size() == kEcmSectionSize);
  return s;
}

void init_ok(CaSdk& ca) {
  CHECK(ca.init(kSubscriber, kSalt.data(), kSalt.size(), KdfParams{}) == CaResult::CA_OK);
}

CaResult seed(CaSdk& ca, const char* s) { return ca.set_seed(s, std::strlen(s)); }

CaResult ecm(CaSdk& ca, const Bytes& e, std::uint16_t sid = kSid) {
  return ca.process_ecm(e.data(), e.size(), sid);
}

// AES-128-CBC vectors generated independently with Python `cryptography`
// (CW above, IV 00112233445566778899AABBCCDDEEFF).
// 1: PUSI, payload only (184 = 11 blocks + 8 clear), payload starts 00 00 01.
// 2: adaptation field length 10 (payload 173 = 10 blocks + 13 clear).
const char* kClear1 = "47420010000001e0030a11181f262d343b424950575e656c737a81888f969da4abb2b9c0c7ced5dce3eaf1f8ff060d141b222930373e454c535a61686f767d848b9299a0a7aeb5bcc3cad1d8dfe6edf4fb020910171e252c333a41484f565d646b727980878e959ca3aab1b8bfc6cdd4dbe2e9f0f7fe050c131a21282f363d444b525960676e757c838a91989fa6adb4bbc2c9d0d7dee5ecf3fa01080f161d242b323940474e555c636a71787f868d949ba2a9b0b7bec5ccd3dae1e8";
const char* kScrambled1 = "47420090dc0bda8c1745df056ca353eaca511914ec37b69410f8fb00d0f73de77cccf230ed67dd8d75a9f6d576f5b9aa64268ea71d4cb261ce9dccf3b71e31efee30948b47ada3df35c5f61f79b753a1911fb3752ab498963ee690f4284676620a8a42c1a39020a331441c68798cca17bb0a5651571c67918184423a18d801921674e70fb8df6f51d8866f0e13e93d0a10c76cb9cf3d39bc21d4dd550048fbdb693a964c9af2221d12ac3ba24708922f6068416db7bec5ccd3dae1e8";
const char* kClear2 = "470201310a40000000000000000000010e1b2835424f5c697683909daab7c4d1deebf805121f2c394653606d7a8794a1aebbc8d5e2effc091623303d4a5764717e8b98a5b2bfccd9e6f3000d1a2734414e5b6875828f9ca9b6c3d0ddeaf704111e2b3845525f6c798693a0adbac7d4e1eefb0815222f3c495663707d8a97a4b1becbd8e5f2ff0c192633404d5a6774818e9ba8b5c2cfdce9f603101d2a3744515e6b7885929facb9c6d3e0edfa0714212e3b4855626f7c8996a3b0bd";
const char* kScrambled2 = "470201b10a400000000000000000008cc939d47891f78b19ec44ca7f5d9bd0175ddd60c5272d638e70059b6163918a1a7bec44e0cd54bdaf79222ef9501c4e1903792eff4bd4b652f170f1321125a2d232bef8f38bcae23ec1f2c71f3d9d41c5230596354c7666602076d959c802ee583f33951aa027578bd9172c5c8ad48bcaf06327fab4c5a9d2bc25f46ad6f170d1272a4200f649563d228f8d1257eb22caac3deb6d5207fbdde005d4ffad9afe212e3b4855626f7c8996a3b0bd";

// Ready CA SDK with the correct key and the CW of the vectors cached.
void ready(CaSdk& ca) {
  init_ok(ca);
  CHECK(seed(ca, kSeedOk) == CaResult::CA_OK);
  CHECK(ecm(ca, make_ecm(user_key_for(kSeedOk), kCw, kSid)) == CaResult::CA_OK);
}

}  // namespace

// --- Argon2id (TR-20) ---

static void argon2id_reference_vector() {
  // Reference test vector of the Argon2 implementation (phc-winner-argon2,
  // src/test.c): Argon2id v0x13, t=2, m=2^16 KiB, p=1, "password", "somesalt", 32 bytes.
  const char* pwd = "password";
  const char* salt = "somesalt";
  Bytes out(32);
  KdfParams p;
  p.memory_kib = 1u << 16;
  p.iterations = 2;
  p.parallelism = 1;
  CHECK(argon2id_derive(reinterpret_cast<const std::uint8_t*>(pwd), 8,
                        reinterpret_cast<const std::uint8_t*>(salt), 8, p, out.data(), out.size()));
  CHECK(out == from_hex("09316115d5cf24ed5a15a31a3ba326e5cf32edc24702987c02b6566f61913cf7"));
}

// Independent vectors for the test environment (seed Ab3dEf6hIj9kLm2n, salt
// 8f1c...c5d6, default parameters): user key from the `argon2` command-line
// tool, ECM for service 101 with the CW above built with Python `cryptography`
// (AESGCM) following headend-interface.md section 6, including CRC_32.
const char* kUserKeyVector = "4e81e4633c1ca6683982d6a530e82cdd";
const char* kEcmVector =
    "80b0360065c10000000102030405060708090a0b0c0ffd73c057ee6bb27ec52a67c3b28e075142da25cade7761e605ae8eeaa41a3a272cd72d";

static void independent_vectors() {
  CHECK(user_key_for(kSeedOk) == from_hex(kUserKeyVector));
  CaSdk ca;
  init_ok(ca);
  CHECK(seed(ca, kSeedOk) == CaResult::CA_OK);
  CHECK(ecm(ca, from_hex(kEcmVector)) == CaResult::CA_OK);
  const auto& cw = CaSdkTestAccess::cw(ca);
  CHECK(Bytes(cw.begin(), cw.end()) == kCw);
  Bytes p = from_hex(kScrambled1);
  CHECK(ca.descramble(p.data(), p.size()) == CaResult::CA_OK);
  CHECK(p == from_hex(kClear1));
}

// --- init / set_seed ---

static void init_checks_its_input() {
  CaSdk ca;
  KdfParams bad_iter;
  bad_iter.iterations = 0;
  KdfParams bad_lanes;
  bad_lanes.parallelism = 0;
  KdfParams bad_mem;
  bad_mem.memory_kib = 4;
  CHECK(ca.init("", kSalt.data(), kSalt.size(), KdfParams{}) == CaResult::CA_INVALID_DATA);
  CHECK(ca.init(kSubscriber, kSalt.data(), 15, KdfParams{}) == CaResult::CA_INVALID_DATA);
  CHECK(ca.init(kSubscriber, nullptr, 16, KdfParams{}) == CaResult::CA_INVALID_DATA);
  CHECK(ca.init(kSubscriber, kSalt.data(), kSalt.size(), bad_iter) == CaResult::CA_INVALID_DATA);
  CHECK(ca.init(kSubscriber, kSalt.data(), kSalt.size(), bad_lanes) == CaResult::CA_INVALID_DATA);
  CHECK(ca.init(kSubscriber, kSalt.data(), kSalt.size(), bad_mem) == CaResult::CA_INVALID_DATA);
  CHECK(ca.init(kSubscriber, kSalt.data(), kSalt.size(), KdfParams{}) == CaResult::CA_OK);
}

static void set_seed_before_init_is_error() {
  CaSdk ca;
  CHECK(seed(ca, kSeedOk) == CaResult::CA_ERROR);
}

static void set_seed_derives_the_user_key() {  // TR-20
  CaSdk ca;
  init_ok(ca);
  CHECK(seed(ca, kSeedOk) == CaResult::CA_OK);
  const auto& k = CaSdkTestAccess::user_key(ca);
  CHECK(Bytes(k.begin(), k.end()) == user_key_for(kSeedOk));
}

// --- process_ecm (TR-07, TR-21) ---

static void ecm_without_key_is_no_key() {
  CaSdk ca;
  init_ok(ca);
  CHECK(ecm(ca, make_ecm(user_key_for(kSeedOk), kCw, kSid)) == CaResult::CA_NO_KEY);
}

static void ecm_correct_key_caches_cw() {
  CaSdk ca;
  ready(ca);
  const auto& cw = CaSdkTestAccess::cw(ca);
  CHECK(Bytes(cw.begin(), cw.end()) == kCw);
}

static void ecm_wrong_key_is_invalid_auth() {
  CaSdk ca;
  init_ok(ca);
  CHECK(seed(ca, kSeedWrong) == CaResult::CA_OK);
  CHECK(ecm(ca, make_ecm(user_key_for(kSeedOk), kCw, kSid)) == CaResult::CA_INVALID_AUTH);
  CHECK(all_zero(CaSdkTestAccess::cw(ca).data(), kCwSize));
}

static void ecm_aad_is_checked() {
  CaSdk ca;
  init_ok(ca);
  CHECK(seed(ca, kSeedOk) == CaResult::CA_OK);
  const Bytes key = user_key_for(kSeedOk);
  EcmOptions other_period;
  other_period.aad_crypto_period_id = 1;  // section says 0
  CHECK(ecm(ca, make_ecm(key, kCw, kSid, other_period)) == CaResult::CA_INVALID_AUTH);
  EcmOptions other_service;
  other_service.aad_service_id = 102;
  CHECK(ecm(ca, make_ecm(key, kCw, kSid, other_service)) == CaResult::CA_INVALID_AUTH);
  // crypto_period_id is taken from the section into the AAD.
  EcmOptions period1;
  period1.crypto_period_id = 1;
  period1.aad_crypto_period_id = 1;
  CHECK(ecm(ca, make_ecm(key, kCw, kSid, period1)) == CaResult::CA_OK);
}

static void ecm_tampered_is_invalid_auth() {
  CaSdk ca;
  init_ok(ca);
  CHECK(seed(ca, kSeedOk) == CaResult::CA_OK);
  Bytes e = make_ecm(user_key_for(kSeedOk), kCw, kSid);
  e[25] ^= 0x01;  // encrypted_cw
  CHECK(ecm(ca, e) == CaResult::CA_INVALID_AUTH);
  e = make_ecm(user_key_for(kSeedOk), kCw, kSid);
  e[45] ^= 0x01;  // gcm_tag
  CHECK(ecm(ca, e) == CaResult::CA_INVALID_AUTH);
}

static void ecm_malformed_is_invalid_data() {
  CaSdk ca;
  init_ok(ca);
  CHECK(seed(ca, kSeedOk) == CaResult::CA_OK);
  const Bytes good = make_ecm(user_key_for(kSeedOk), kCw, kSid);

  Bytes e = good;
  e.pop_back();
  CHECK(ca.process_ecm(e.data(), e.size(), kSid) == CaResult::CA_INVALID_DATA);  // length
  e = good;
  e[0] = 0x81;
  CHECK(ecm(ca, e) == CaResult::CA_INVALID_DATA);  // table_id
  e = good;
  e[2] = 53;
  CHECK(ecm(ca, e) == CaResult::CA_INVALID_DATA);  // section_length
  CHECK(ecm(ca, good, 102) == CaResult::CA_INVALID_DATA);  // table_id_extension != service_id
  e = good;
  e[5] = 0xC0;
  CHECK(ecm(ca, e) == CaResult::CA_INVALID_DATA);  // current_next_indicator
  e = good;
  e[6] = 1;
  CHECK(ecm(ca, e) == CaResult::CA_INVALID_DATA);  // section_number
  CHECK(ca.process_ecm(nullptr, 0, kSid) == CaResult::CA_INVALID_DATA);
  CHECK(ecm(ca, good) == CaResult::CA_OK);  // the next repetition is accepted
}

static void ecm_restore_compares_only() {
  CaSdk ca;
  ready(ca);
  const Bytes key = user_key_for(kSeedOk);
  CHECK(ecm(ca, make_ecm(key, kCw, kSid)) == CaResult::CA_OK);  // same CW
  Bytes other = kCw;
  other[0] ^= 0xFF;
  CHECK(ecm(ca, make_ecm(key, other, kSid)) == CaResult::CA_CW_CHANGED);
  const auto& cw = CaSdkTestAccess::cw(ca);
  CHECK(Bytes(cw.begin(), cw.end()) == kCw);  // cached CW kept
}

static void ecm_for_other_service_while_cw_cached_is_refused() {
  CaSdk ca;
  ready(ca);
  CHECK(ecm(ca, make_ecm(user_key_for(kSeedOk), kCw, 102), 102) == CaResult::CA_INVALID_DATA);
}

// --- descramble (TR-22) ---

static void descramble_vectors() {
  CaSdk ca;
  ready(ca);
  Bytes p = from_hex(kScrambled1);
  const Bytes p2 = from_hex(kScrambled2);
  p.insert(p.end(), p2.begin(), p2.end());
  Bytes expected = from_hex(kClear1);
  const Bytes c2 = from_hex(kClear2);
  expected.insert(expected.end(), c2.begin(), c2.end());
  CHECK(ca.descramble(p.data(), p.size()) == CaResult::CA_OK);
  CHECK(p == expected);
  CHECK(p[4] == 0x00 && p[5] == 0x00 && p[6] == 0x01);  // PES start code (TR-23 basis)
}

static void descramble_tsc_11_and_00() {
  CaSdk ca;
  ready(ca);
  Bytes p = from_hex(kScrambled1);
  p[3] |= 0xC0;  // 11
  CHECK(ca.descramble(p.data(), p.size()) == CaResult::CA_OK);
  CHECK(p == from_hex(kClear1));

  Bytes clear = from_hex(kClear1);
  const Bytes before = clear;
  CHECK(ca.descramble(clear.data(), clear.size()) == CaResult::CA_OK);
  CHECK(clear == before);  // 00 passes unchanged
}

static void descramble_adaptation_only_packet() {
  CaSdk ca;
  ready(ca);
  Bytes p(188, 0xFF);
  p[0] = 0x47;
  p[1] = 0x02;
  p[2] = 0x00;
  p[3] = 0xA0;  // scrambled 10, adaptation field only
  p[4] = 183;
  Bytes expected = p;
  expected[3] = 0x20;
  CHECK(ca.descramble(p.data(), p.size()) == CaResult::CA_OK);
  CHECK(p == expected);
}

static void descramble_errors() {
  CaSdk ca;
  init_ok(ca);
  Bytes p = from_hex(kScrambled1);
  CHECK(ca.descramble(p.data(), p.size()) == CaResult::CA_NO_KEY);
  ready(ca);
  CHECK(ca.descramble(p.data(), 187) == CaResult::CA_INVALID_DATA);
  CHECK(ca.descramble(p.data(), 0) == CaResult::CA_INVALID_DATA);
  Bytes two = from_hex(kScrambled1);
  Bytes bad = from_hex(kScrambled2);
  bad[0] = 0x00;  // lost sync in the second packet
  two.insert(two.end(), bad.begin(), bad.end());
  const Bytes before = two;
  CHECK(ca.descramble(two.data(), two.size()) == CaResult::CA_INVALID_DATA);
  CHECK(two == before);  // nothing changed
}

// --- Key erasure (FR-86 / T-86, FR-102 / T-102) ---

static void t86_reset_erases_all_keys() {
  CaSdk ca;
  ready(ca);
  CHECK(!all_zero(CaSdkTestAccess::user_key(ca).data(), kUserKeySize));
  CHECK(!all_zero(CaSdkTestAccess::cw(ca).data(), kCwSize));
  CHECK(ca.reset() == CaResult::CA_OK);
  CHECK(all_zero(CaSdkTestAccess::user_key(ca).data(), kUserKeySize));
  CHECK(all_zero(CaSdkTestAccess::cw(ca).data(), kCwSize));
  Bytes p = from_hex(kScrambled1);
  CHECK(ca.descramble(p.data(), p.size()) == CaResult::CA_NO_KEY);
  CHECK(ecm(ca, make_ecm(user_key_for(kSeedOk), kCw, kSid)) == CaResult::CA_NO_KEY);
  // init values kept: retry after key_invalid works without init.
  CHECK(seed(ca, kSeedOk) == CaResult::CA_OK);
  CHECK(ecm(ca, make_ecm(user_key_for(kSeedOk), kCw, kSid)) == CaResult::CA_OK);
}

static void t102_clear_cw_erases_only_the_cw() {
  CaSdk ca;
  ready(ca);
  CHECK(ca.clear_cw() == CaResult::CA_OK);
  CHECK(all_zero(CaSdkTestAccess::cw(ca).data(), kCwSize));
  CHECK(!all_zero(CaSdkTestAccess::user_key(ca).data(), kUserKeySize));
  Bytes p = from_hex(kScrambled1);
  CHECK(ca.descramble(p.data(), p.size()) == CaResult::CA_NO_KEY);
  // Next service: the key is still valid.
  Bytes cw2 = kCw;
  cw2[15] ^= 0x5A;
  CHECK(ecm(ca, make_ecm(user_key_for(kSeedOk), cw2, 102), 102) == CaResult::CA_OK);
}

// --- Log (ARCH-28 CA_OP; TR-24 no key in the log) ---

static void log_ca_op_records_without_secrets() {
  g_log.clear();
  rx::log::set_sink([](const std::string& l) { g_log.push_back(l); });
  {
    CaSdk ca;
    ready(ca);
    Bytes p = from_hex(kScrambled1);
    ca.descramble(p.data(), p.size());
    ca.clear_cw();
    ca.reset();
  }
  rx::log::set_sink(nullptr);
  const std::vector<std::string> expected = {
      "CA CA_OP op=init result=CA_OK", "CA CA_OP op=set_seed result=CA_OK",
      "CA CA_OP op=process_ecm result=CA_OK", "CA CA_OP op=clear_cw result=CA_OK",
      "CA CA_OP op=reset result=CA_OK"};
  CHECK(g_log.size() == expected.size());  // nothing for descramble
  for (std::size_t i = 0; i < std::min(g_log.size(), expected.size()); ++i)
    CHECK(g_log[i].find(expected[i]) != std::string::npos);

  auto hex = [](const Bytes& b) {
    std::string s;
    char buf[3];
    for (auto x : b) {
      std::snprintf(buf, sizeof buf, "%02x", x);
      s += buf;
    }
    return s;
  };
  for (const auto& l : g_log) {
    CHECK(l.find(kSeedOk) == std::string::npos);
    CHECK(l.find(hex(kCw)) == std::string::npos);
    CHECK(l.find(hex(user_key_for(kSeedOk))) == std::string::npos);
  }
}

static void crypto_period_change_is_logged() {  // ARCH-08, DECISIONS.md D-29
  g_log.clear();
  rx::log::set_sink([](const std::string& l) { g_log.push_back(l); });
  {
    CaSdk ca;
    ready(ca);
    EcmOptions o;
    o.crypto_period_id = 1;
    o.aad_crypto_period_id = 1;
    CHECK(ecm(ca, make_ecm(user_key_for(kSeedOk), kCw, kSid, o)) == CaResult::CA_OK);
  }
  rx::log::set_sink(nullptr);
  bool found = false;
  for (const auto& l : g_log) found = found || l.find("CA CRYPTO_PERIOD from=0 to=1") != std::string::npos;
  CHECK(found);
}

int main() {
  rx::log::set_sink(nullptr);
  RUN(crypto_period_change_is_logged);
  RUN(argon2id_reference_vector);
  RUN(independent_vectors);
  RUN(init_checks_its_input);
  RUN(set_seed_before_init_is_error);
  RUN(set_seed_derives_the_user_key);
  RUN(ecm_without_key_is_no_key);
  RUN(ecm_correct_key_caches_cw);
  RUN(ecm_wrong_key_is_invalid_auth);
  RUN(ecm_aad_is_checked);
  RUN(ecm_tampered_is_invalid_auth);
  RUN(ecm_malformed_is_invalid_data);
  RUN(ecm_restore_compares_only);
  RUN(ecm_for_other_service_while_cw_cached_is_refused);
  RUN(descramble_vectors);
  RUN(descramble_tsc_11_and_00);
  RUN(descramble_adaptation_only_packet);
  RUN(descramble_errors);
  RUN(t86_reset_erases_all_keys);
  RUN(t102_clear_cw_erases_only_the_cw);
  RUN(log_ca_op_records_without_secrets);
  return TEST_RESULT();
}
