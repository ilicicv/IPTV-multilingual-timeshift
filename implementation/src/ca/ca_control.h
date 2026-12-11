// CA control, ARCH-08: connects the receiver logic with the CA SDK.
// Requirements: FR-03, FR-05, FR-09, FR-10, FR-86, FR-102, TR-21, TR-24.
//
// Checks the form of a confirmed key (16 characters A-Z, a-z, 0-9) and calls
// `set_seed` on a worker thread; opens the ECM section filter on the CA_PID;
// passes ECM sections to `process_ecm` without interpreting them and maps
// the results; after the control word only a repetition that differs from
// the last processed section is passed again (the CA SDK logs a changed
// crypto_period_id; ARCH-08 "checks repetitions"). `clear_cw` on a service change, `reset` on key_invalid and at exit.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "ca/ca_sdk.h"
#include "common/control_loop.h"
#include "demux/live_demux.h"

namespace rx::ca {

// Result of one ECM for the Zapper.
enum class EcmOutcome { cw_ready, key_invalid, discarded, cw_changed, no_key };

class CaControl {
 public:
  CaControl(ControlContext& control, CaSdk& sdk, rx::demux::LiveDemux& demux);
  ~CaControl();

  static bool key_form_valid(const std::string& key);

  // Starts `set_seed` on a worker thread; `done(result)` runs on the control
  // thread: "ok", "invalid_key_format" (no Argon2id) or "internal_error".
  // The caller's copy of the key should be cleared after this call.
  void submit_key(std::string key, std::function<void(const std::string& result)> done);

  // ECM filter on the CA_PID of the PMT.
  rx::demux::ChannelId open_ecm_filter(std::uint16_t ca_pid);
  // Every ECM section of the service. `repetition`: true when the section is
  // byte-equal to the last processed one (not passed to the CA SDK again).
  EcmOutcome on_ecm(const std::vector<std::uint8_t>& section, std::uint16_t service_id, bool* repetition = nullptr);

  void clear_cw();  // service change, failed start, removed service, end after reconnect_failed
  void reset();     // key_invalid and exit

 private:
  ControlContext& control_;
  CaSdk& sdk_;
  rx::demux::LiveDemux& demux_;
  std::thread worker_;
  std::shared_ptr<bool> alive_;
  std::vector<std::uint8_t> last_ecm_;  // last processed section (bytes only)
  EcmOutcome last_outcome_ = EcmOutcome::discarded;
};

}  // namespace rx::ca
