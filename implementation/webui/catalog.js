// Message catalog (spec/02-requirements.md section 4). The middleware sends
// codes only; every user-facing text comes from here.
"use strict";

const CATALOG = {
  // key dialog, red under the input field
  invalid_key_format: { text: "Invalid key.", where: "dialog" },
  key_invalid: { text: "Invalid key. Please try again.", where: "dialog" },
  internal_error: { text: "An internal error occurred.", where: "dialog" },
  // centre of the screen, until the next user action
  service_unavailable: { text: "The service is currently unavailable.", where: "center" },
  no_stream: { text: "The service is currently unavailable.", where: "center" },
  pat_pmt_timeout: { text: "The service is currently unavailable.", where: "center" },
  ecm_timeout: { text: "The service is currently unavailable.", where: "center" },
  rtsp_setup_failed: { text: "The service cannot be started.", where: "center" },
  pipeline_error: { text: "The service cannot be started.", where: "center" },
  unexpected_pat: { text: "Invalid stream content.", where: "center" },
  service_mismatch: { text: "Invalid stream content.", where: "center" },
  unsupported_stream: { text: "Invalid stream content.", where: "center" },
  descrambling_failed: { text: "The content cannot be descrambled.", where: "center" },
  reconnect_failed: { text: "Failed to reconnect. Please try again later.", where: "center" },
  // no message
  invalid_state: null, invalid_argument: null, aborted: null, unauthorized: null,
};

const TEXT = {
  verifying: "Verifying key...",
  loading_services: "Loading services...",
  services_unavailable: "The service list is currently unavailable.",
  reconnecting: "Reconnecting...",
  key_during_playback: "Key entry is not available during playback.",
  epg_unavailable: "EPG data is currently unavailable.",
  unknown_language: "Unknown",
  live: "LIVE",
};

// ISO 639-2 codes shown with their name when known; others as the code.
const LANGUAGE_NAMES = { eng: "English", srp: "Serbian", hrv: "Croatian", deu: "German", ger: "German",
  fra: "French", fre: "French", ita: "Italian", spa: "Spanish", rus: "Russian", bos: "Bosnian", slv: "Slovenian" };

function languageName(code) {
  if (!code || code === "und") return TEXT.unknown_language;
  return LANGUAGE_NAMES[code] || code;
}
