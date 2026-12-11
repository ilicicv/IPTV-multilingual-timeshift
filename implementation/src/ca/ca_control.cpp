#include "ca/ca_control.h"

#include <openssl/crypto.h>

#include <cctype>

#include "common/log.h"

namespace rx::ca {

CaControl::CaControl(ControlContext& control, CaSdk& sdk, rx::demux::LiveDemux& demux)
    : control_(control), sdk_(sdk), demux_(demux), alive_(std::make_shared<bool>(true)) {}

CaControl::~CaControl() {
  *alive_ = false;
  if (worker_.joinable()) worker_.join();
}

bool CaControl::key_form_valid(const std::string& key) {
  if (key.size() != 16) return false;
  for (char c : key)
    if (!std::isalnum(static_cast<unsigned char>(c))) return false;  // A-Z, a-z, 0-9 (ASCII)
  return true;
}

void CaControl::submit_key(std::string key, std::function<void(const std::string&)> done) {
  if (!key_form_valid(key)) {
    OPENSSL_cleanse(key.data(), key.size());
    done("invalid_key_format");  // no Argon2id for an invalid form
    return;
  }
  if (worker_.joinable()) worker_.join();  // at most one derivation at a time
  auto alive = alive_;
  worker_ = std::thread([this, alive, key = std::move(key), done]() mutable {
    const CaResult r = sdk_.set_seed(key.data(), key.size());
    OPENSSL_cleanse(key.data(), key.size());
    control_.post([alive, r, done]() {
      if (*alive) done(r == CaResult::CA_OK ? "ok" : "internal_error");
    });
  });
}

rx::demux::ChannelId CaControl::open_ecm_filter(std::uint16_t ca_pid) {
  last_ecm_.clear();
  last_outcome_ = EcmOutcome::discarded;
  return demux_.live_section_open(ca_pid, rx::demux::kTableIdEcm);
}

EcmOutcome CaControl::on_ecm(const std::vector<std::uint8_t>& s, std::uint16_t service_id, bool* repetition) {
  // The ECM is not interpreted here (HANDOFF.md rule 9): a repetition with the
  // same bytes as the last processed section gives the same result.
  const bool same = !last_ecm_.empty() && s == last_ecm_ && last_outcome_ != EcmOutcome::discarded;
  if (repetition) *repetition = same;
  if (same) return last_outcome_;
  EcmOutcome o;
  switch (sdk_.process_ecm(s.data(), s.size(), service_id)) {
    case CaResult::CA_OK: o = EcmOutcome::cw_ready; break;
    case CaResult::CA_INVALID_AUTH: o = EcmOutcome::key_invalid; break;
    case CaResult::CA_CW_CHANGED: o = EcmOutcome::cw_changed; break;
    case CaResult::CA_NO_KEY: o = EcmOutcome::no_key; break;
    default: o = EcmOutcome::discarded; break;  // CA_INVALID_DATA: wait for the next repetition
  }
  last_ecm_ = s;
  last_outcome_ = o;
  return o;
}

void CaControl::clear_cw() {
  last_ecm_.clear();
  last_outcome_ = EcmOutcome::discarded;
  sdk_.clear_cw();
}

void CaControl::reset() {
  last_ecm_.clear();
  last_outcome_ = EcmOutcome::discarded;
  sdk_.reset();
}

}  // namespace rx::ca
