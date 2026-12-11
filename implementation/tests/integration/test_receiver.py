"""Integration tests: headless receiver (test build) against the simulated
headend, through the WebSocket API and the receiver log. Test IDs refer to
design/07-test-spec.md; only what the middleware decides or logs is checked
here (the presentation is tested in the browser, see README)."""
from __future__ import annotations

import os
import time

import pytest

from rxtest import SEED, Headend, Receiver, WsClosed

ZAP_TIMEOUT = 20


@pytest.fixture
def he():
    h = Headend()
    yield h
    h.stop()


@pytest.fixture
def rx(he):
    r = Receiver(he)
    yield r
    r.stop()


def start_playing(rx, ws=None):
    ws = ws or rx.connect()
    assert ws.command("key.set", key=SEED, timeout=ZAP_TIMEOUT)["payload"]["success"]
    ws.event("service.changed", timeout=ZAP_TIMEOUT)
    return ws


def state(ws):
    return ws.command("state.get")["payload"]


# ---------------------------------------------------------------- key, start, API

def test_T01_T89_snapshot_at_start(rx):
    ws = rx.connect()
    s = state(ws)
    assert s["state"] == "IDLE" and s["key"] == "none" and s["volume"] == {"level": 20, "muted": False}
    assert s["error_code"] is None and s["number_entry"] == "" and "last_event_seq" in s


def test_T03_key_form_check(rx):
    ws = rx.connect()
    for bad in ["short", "Abcdefgh1234567!", "Abcdefgh123456789", "Abcdefgh1234567č"]:
        r = ws.command("key.set", key=bad)
        assert r["payload"] == {"success": False, "error_code": "invalid_key_format"}
    assert state(ws)["key"] == "none"
    assert not rx.records("CA", "CA_OP") or all(r["op"] != "set_seed" for r in rx.records("CA", "CA_OP"))
    assert "Abcdefgh" not in rx.log()


def test_T04_T05_T40_T51_T82_first_service(rx):
    ws = rx.connect()
    ws.command("key.set", key=SEED)
    ws.event("key.state-changed", state="entered")
    ws.event("key.state-changed", state="verifying", timeout=ZAP_TIMEOUT)
    ws.event("key.state-changed", state="valid", timeout=ZAP_TIMEOUT)
    ch = ws.event("service.changed", timeout=ZAP_TIMEOUT)["payload"]
    assert ch["service_id"] == 101 and ch["number"] == 1
    lang = ws.event("audio.language-changed")["payload"]
    assert lang == {"audio_pid": 257, "language": "eng"}  # first audio stream
    s = state(ws)
    assert s["state"] == "PLAYING" and s["substate"] == "LIVE" and s["reception"] == "RECEIVING"
    assert s["volume"] == {"level": 20, "muted": False}
    # T-82: recording starts only after the CA_OK of the ECM.
    ok = rx.wait_record("CA", "CA_OP", op="process_ecm", result="CA_OK")
    rec = rx.wait_record("MP", "RECORD")
    assert rec["t"] >= ok["t"]
    # Secrets never in the log.
    assert SEED not in rx.log() and "key=***" in rx.log()


def test_T06_key_before_service_list(he):
    he.control(rest_mode="delay", rest_delay_s=4)  # the first download is still loading
    rx = Receiver(he)
    try:
        ws = rx.connect()
        assert state(ws)["service_list"] == "loading"
        assert ws.command("key.set", key=SEED)["payload"]["success"]
        assert state(ws)["state"] == "IDLE"
        ch = ws.event("service.changed", timeout=ZAP_TIMEOUT)["payload"]
        assert ch["service_id"] == 101
    finally:
        rx.stop()


def test_T08_key_request_during_playback(rx):
    ws = start_playing(rx)
    r = ws.command("key.request")["payload"]
    assert r == {"success": False, "error_code": "invalid_state", "command": "key.request", "state": "PLAYING"}


def test_T09_T10_key_rejection_and_retry(rx):
    ws = rx.connect()
    ws.command("key.set", key="Wrongkey12345678")
    ws.event("key.state-changed", state="invalid", timeout=ZAP_TIMEOUT)
    ws.event("error", error_code="key_invalid")
    s = state(ws)
    assert s["state"] == "IDLE" and s["error_code"] == "key_invalid"
    rx.wait_record("CA", "CA_OP", op="reset", result="CA_OK")
    assert not rx.records("MP", "RECORD")  # nothing recorded
    assert ws.command("key.request")["payload"]["success"]  # T-96: dialog may open again
    start_playing(rx, ws)
    assert state(ws)["key"] == "valid"


def test_T87_T88_accepted_completed_rejected(rx):
    ws = rx.connect()
    cid = ws.send_command("volume.up")
    a = ws.wait(lambda m: m["id"] == cid)
    assert a == {"id": cid, "type": "accepted", "payload": {}}
    r = ws.command("playback.toggle-pause")
    assert r["payload"] == {"success": False, "error_code": "invalid_state", "command": "playback.toggle-pause",
                            "state": "IDLE"}
    assert not [m for m in ws.all if m["id"] == r["id"] and m["type"] == "accepted"]


def test_T90_auth_origin_and_reconnect(rx):
    from rxtest import Ws
    with pytest.raises(WsClosed):
        Ws(rx.port, "http://evil.example")  # wrong Origin: handshake refused
    w = Ws(rx.port, rx.origin)
    r = w.command("session.auth", token="0" * 32)
    assert r["payload"]["error_code"] == "unauthorized"
    time.sleep(0.3)
    assert w.closed
    a = rx.connect()
    b = rx.connect()  # replaces a
    time.sleep(0.3)
    assert a.closed and not b.closed
    s = state(b)
    assert s["last_event_seq"] >= 0


# ---------------------------------------------------------------- channel change

def test_T12_T13_T14_T15_next_prev_wrap(rx):
    ws = start_playing(rx)
    seq = []
    for cmd in ["service.next", "service.next", "service.next", "service.prev"]:
        r = ws.command(cmd, timeout=ZAP_TIMEOUT)
        assert r["payload"]["success"], r
        seq.append(state(ws)["service"]["service_id"])
    assert seq == [102, 103, 101, 103]


def test_T16_change_during_change(rx):
    ws = start_playing(rx)
    a = ws.send_command("service.next")
    b = ws.send_command("service.next")
    ra = ws.completed(a, ZAP_TIMEOUT)
    assert ra["payload"] == {"success": False, "error_code": "aborted"}
    assert ws.completed(b, ZAP_TIMEOUT)["payload"]["success"]
    assert state(ws)["service"]["service_id"] == 103


def test_T17_T18_T19_number_entry(rx):
    ws = start_playing(rx)
    ws.command("service.digit", digit=3)
    assert ws.command("service.number-confirm", timeout=ZAP_TIMEOUT)["payload"]["success"]
    assert state(ws)["service"]["service_id"] == 103
    ws.command("service.digit", digit=2)
    ws.event("service.number-entry", digits="")  # after 2 s
    ws.event("service.changed", timeout=ZAP_TIMEOUT, service_id=102)
    ws.command("service.digit", digit=9)
    r = ws.command("service.number-confirm")
    assert r["payload"]["success"]
    assert state(ws)["service"]["service_id"] == 102  # unknown number: no change


def test_T21_select_and_T102_clear_cw(rx):
    ws = start_playing(rx)
    assert ws.command("service.select", service_id=103, timeout=ZAP_TIMEOUT)["payload"]["success"]
    close = rx.wait_record("MP", "MP_OP", op="close")
    clear = rx.wait_record("CA", "CA_OP", op="clear_cw")
    assert clear["t"] >= close["t"]
    assert ws.command("service.select", service_id=999)["payload"]["error_code"] == "invalid_argument"


def test_T44_volume_kept_across_change(rx):
    ws = start_playing(rx)
    for _ in range(2):
        ws.command("volume.up")
    ws.command("volume.toggle-mute")
    ws.command("service.next", timeout=ZAP_TIMEOUT)
    assert state(ws)["volume"] == {"level": 30, "muted": True}
    ws.command("volume.down")  # T-43: unmute and change from the level before muting
    assert state(ws)["volume"] == {"level": 25, "muted": False}


def test_T103_channel_change_time(rx):
    ws = start_playing(rx)
    for cmd, kw in [("service.next", {})] * 4 + [("service.select", {"service_id": 101})]:
        cid = ws.send_command(cmd, **kw)
        assert ws.completed(cid, ZAP_TIMEOUT)["payload"]["success"]
        cmd_t = [r for r in rx.records("API", "CMD") if r["id"] == cid][0]["t"]
        frame_t = [r["t"] for r in rx.records("MPA", "FIRST_FRAME") if r["t"] >= cmd_t][0]
        assert frame_t - cmd_t <= 3.0, (cmd, frame_t - cmd_t)  # T-103: CMD to FIRST_FRAME <= 3 s


# ---------------------------------------------------------------- timeshift

def test_T26_T28_T30_T38_pause_jump_live(rx):
    ws = start_playing(rx)
    time.sleep(12)
    assert ws.command("playback.toggle-pause")["payload"]["success"]
    assert state(ws)["substate"] == "PAUSED"
    time.sleep(2.5)
    assert state(ws)["offset_s"] >= 2
    assert ws.command("playback.toggle-pause")["payload"]["success"]
    assert state(ws)["substate"] == "TIMESHIFT"
    r = ws.command("timeshift.rewind")
    assert r["payload"]["success"]
    seek = rx.records("ZAP", "SEEK")[-1]
    assert seek["total_s"] == "-10" and seek["presses"] == "1"
    assert state(ws)["offset_s"] >= 10
    assert ws.command("timeshift.live")["payload"]["success"]
    s = state(ws)
    assert s["substate"] == "LIVE" and s["offset_s"] == 0


def test_T32_T34_forward_at_live_and_combined(rx):
    ws = start_playing(rx)
    time.sleep(8)
    assert ws.command("timeshift.forward")["payload"]["success"]
    assert state(ws)["substate"] == "LIVE" and not rx.records("ZAP", "SEEK")
    ids = [ws.send_command("timeshift.rewind") for _ in range(3)]
    for i in ids:
        assert ws.completed(i)["payload"]["success"]
    seeks = rx.records("ZAP", "SEEK")
    assert len(seeks) == 1 and seeks[0]["presses"] == "3"
    total = int(seeks[0]["total_s"])
    assert -30 <= total <= -5  # clamped to the kept content (about 8 s)


def test_T50_T52_language_change_and_preference(rx):
    ws = start_playing(rx)
    s = state(ws)
    assert [l["language"] for l in s["languages"]] == ["eng", "srp"]
    assert ws.command("audio.select", audio_pid=258)["payload"]["success"]
    ws.event("audio.language-changed", audio_pid=258)
    rx.wait_record("DMX", "PLAYBACK_PIDS", audio_pid="0x0102")
    ws.command("service.next", timeout=ZAP_TIMEOUT)  # 102 has srp only
    ws.command("service.prev", timeout=ZAP_TIMEOUT)  # back to 101: srp preferred
    assert state(ws)["audio_pid"] == 258
    assert ws.command("audio.select", audio_pid=999)["payload"]["error_code"] == "invalid_argument"


def test_T98_untagged_audio_keeps_preference(rx):
    ws = start_playing(rx)
    ws.command("audio.select", audio_pid=258)  # preference srp
    ws.command("service.select", service_id=103, timeout=ZAP_TIMEOUT)
    s = state(ws)
    assert s["languages"] == [{"audio_pid": 257, "language": "und"}]
    ws.command("audio.select", audio_pid=257)
    ws.command("service.select", service_id=101, timeout=ZAP_TIMEOUT)
    assert state(ws)["audio_pid"] == 258


# ---------------------------------------------------------------- failures of a start

@pytest.mark.parametrize("opts,code", [
    ({"refuse_setup": True}, "rtsp_setup_failed"),
    ({"no_rtp": True}, "no_stream"),
    ({"no_psi": True}, "pat_pmt_timeout"),
    ({"no_ecm": True}, "ecm_timeout"),
    ({"two_programs": True}, "unexpected_pat"),
    ({"program_number": 555}, "service_mismatch"),
    ({"no_video": True}, "unsupported_stream"),
    ({"ca_system_id": 0x1234}, "unsupported_stream"),
    ({"wrong_cw": True}, "descrambling_failed"),
])
def test_T61_T78_T79_T80_T84_start_failures(rx, he, opts, code):
    ws = start_playing(rx)
    he.control(services={"102": opts})
    r = ws.command("service.next", timeout=ZAP_TIMEOUT)
    assert r["payload"] == {"success": False, "error_code": code}
    s = state(ws)
    assert s["state"] == "IDLE" and s["error_code"] == code and s["key"] == "valid"
    rx.wait_record("ZAP", "ERROR", code=code)
    # T-63: selecting again starts again (here: the stream is repaired).
    he.control(services={"102": {k: (None if k == "program_number" else (0xF123 if k == "ca_system_id" else False))
                                 for k in opts}})
    assert ws.command("service.select", service_id=102, timeout=ZAP_TIMEOUT)["payload"]["success"]


def test_T73_invalid_stream_address(he):
    he.control(services={"101": {"rtsp_url": ""}})
    rx = Receiver(he)
    try:
        ws = rx.connect()
        ws.command("key.set", key=SEED)
        ws.event("error", error_code="service_unavailable", timeout=ZAP_TIMEOUT)
        assert not [r for r in rx.records("RTSP", "RTSP_REQ") if r["method"] == "SETUP"]
        assert state(ws)["key"] == "entered"  # failed before the ECM
    finally:
        rx.stop()


def test_ecm_bad_tag_is_key_invalid(rx, he):
    he.control(services={"101": {"bad_ecm_tag": True}})
    ws = rx.connect()
    ws.command("key.set", key=SEED)
    ws.event("key.state-changed", state="invalid", timeout=ZAP_TIMEOUT)


# ---------------------------------------------------------------- reception

def test_T53_T54_T57_T101_interruption_and_restore(rx, he):
    ws = start_playing(rx)
    time.sleep(3)
    he.control(services={"101": {"pause_rtp_s": 7}})
    ws.event("reception.state-changed", state="RECONNECTING", timeout=15)
    ws.event("reception.state-changed", state="RECEIVING", timeout=20)
    r = rx.wait_record("RTSP", "RESTORE", result="ok")
    rx.wait_record("MP", "MP_OP", op="mark_reconnect")
    s = state(ws)
    assert s["state"] == "PLAYING" and s["reception"] == "RECEIVING"
    assert int(r["attempt"]) >= 1


def test_T58_failed_restore(rx, he):
    ws = start_playing(rx)
    time.sleep(2)
    he.control(services={"101": {"no_rtp": True}})
    ws.event("reception.state-changed", state="RECONNECTING", timeout=15)
    ws.event("reception.state-changed", state="STOPPED", timeout=30)
    ws.event("error", error_code="reconnect_failed", timeout=5)
    ws.event("playback.state-changed", state="IDLE", timeout=10)
    assert len([r for r in rx.records("RTSP", "RESTORE")]) == 3
    assert state(ws)["error_code"] == "reconnect_failed"


def test_cw_changed_restore_fails(rx, he):
    ws = start_playing(rx)
    he.control(services={"101": {"cw_change_on_restart": True, "pause_rtp_s": 30}})
    ws.event("reception.state-changed", state="RECONNECTING", timeout=15)
    he.control(services={"101": {"pause_rtp_s": 0}})
    rx.wait_record("RTSP", "RESTORE", timeout=20, result="cw_changed")


def test_T60_single_packet_loss(rx, he):
    ws = start_playing(rx)
    he.control(services={"101": {"drop_every": 50}})
    rx.wait_record("IN", "LOSS", timeout=10)
    time.sleep(2)
    s = state(ws)
    assert s["reception"] == "RECEIVING" and not ws.seen("reception.state-changed", state="RECONNECTING")


def test_T59_channel_change_during_restore(rx, he):
    ws = start_playing(rx)
    he.control(services={"101": {"no_rtp": True}})
    ws.event("reception.state-changed", state="RECONNECTING", timeout=15)
    assert ws.command("service.next", timeout=ZAP_TIMEOUT)["payload"]["success"]
    s = state(ws)
    assert s["service"]["service_id"] == 102 and s["reception"] == "RECEIVING"


# ---------------------------------------------------------------- service list, EPG

def test_T71_service_removed_during_playback(he):
    from rxtest import tz_midnight_in
    rx = Receiver(he, env={"TZ": tz_midnight_in(25)})
    try:
        ws = start_playing(rx)
        he.control(hide=[101])  # seen at the midnight download
        ws.event("error", error_code="service_unavailable", timeout=40)
        s = state(ws)
        assert s["state"] == "IDLE" and s["error_code"] == "service_unavailable"
        assert [x["service_id"] for x in s["services"]] == [102, 103]
        close = rx.wait_record("MP", "MP_OP", op="close")
        clear = rx.wait_record("CA", "CA_OP", op="clear_cw")
        assert clear["t"] >= close["t"]
    finally:
        rx.stop()


def test_T76_epg_update_at_midnight(he):
    from rxtest import tz_midnight_in
    rx = Receiver(he, env={"TZ": tz_midnight_in(15)})
    try:
        ws = start_playing(rx)
        start_dates = {r["date"] for r in rx.records("SEM", "REST_REQ") if r["path"] == "/epg"}
        end = time.time() + 30
        while time.time() < end and len(rx.records("SEM", "REST_RSP")) < 6:  # services + 2 x epg, twice
            time.sleep(0.2)
        reqs = [r for r in rx.records("SEM", "REST_REQ") if r["path"] == "/epg"]
        assert len(reqs) == 4  # without a restart (FR-76)
        new_dates = {r["date"] for r in reqs[2:]}
        assert len(new_dates & start_dates) == 1 and len(new_dates - start_dates) == 1  # the next day
    finally:
        rx.stop()


def test_T74_T45_epg(rx):
    ws = start_playing(rx)
    r = ws.command("epg.get")["payload"]
    assert r["success"] and r["events"] and r["date"]
    assert {"service_id", "title", "start", "duration_s", "description"} <= set(r["events"][0])
    s = state(ws)["service"]
    assert s["current_event"] is not None and s["next_event"] is not None
    assert {r["date"] for r in rx.records("SEM", "REST_REQ") if r["path"] == "/epg"} >= {r["date"]}


def test_T69_T48_rest_failures(he):
    he.control(rest_mode="fail", epg_mode="invalid")
    rx = Receiver(he)
    try:
        ws = rx.connect()
        time.sleep(0.5)
        s = state(ws)
        assert s["service_list"] == "unavailable" and s["services"] == []
        assert ws.command("epg.get")["payload"]["events"] == []
    finally:
        rx.stop()


# ---------------------------------------------------------------- exit, configuration

def test_T94_T86_T100_exit(rx):
    start_playing(rx)
    rc = rx.stop()
    assert rc == 0
    log = rx.log()
    assert "SHELL EXIT trigger=window_close" in log  # SIGTERM = end of session (SC-17)
    assert [r for r in rx.records("RTSP", "RTSP_REQ") if r["method"] == "TEARDOWN"]
    assert rx.records("CA", "CA_OP")[-1]["op"] == "reset"


def test_T93_configuration_errors(he, tmp_path):
    import subprocess
    from rxtest import BUILD
    bad = tmp_path / "bad.json"
    bad.write_text('{"subscriber_id":"1","kdf":{"salt_hex":"00"},"rest_base_url":"http://h"}')
    log = tmp_path / "r.log"
    p = subprocess.run([os.path.join(BUILD, "rx_receiver"), "--config", str(bad), "--log", str(log), "--headless"],
                       capture_output=True, text=True, timeout=10)
    assert p.returncode != 0
    assert "CFG CONFIG_ERROR cause=invalid_kdf.salt_hex" in log.read_text()
    p = subprocess.run([os.path.join(BUILD, "rx_receiver"), "--config", str(tmp_path / "none.json"), "--log", str(log),
                        "--headless"], capture_output=True, text=True, timeout=10)
    assert p.returncode != 0 and "CONFIG_ERROR" in log.read_text()


def test_http_port_in_use(he):
    import socket
    a = Receiver(he)
    try:
        import json
        cfg = json.load(open(a.cfg_path))
        b_dir = a.dir + "-b"
        os.makedirs(b_dir)
        path = os.path.join(b_dir, "r.json")
        json.dump(cfg, open(path, "w"))
        import subprocess
        from rxtest import BUILD
        p = subprocess.run([os.path.join(BUILD, "rx_receiver"), "--config", path, "--headless"],
                           capture_output=True, text=True, timeout=10)
        assert p.returncode != 0
        assert "CONFIG_ERROR cause=http_port_unavailable" in open(os.path.join(b_dir, "receiver.log")).read()
    finally:
        a.stop()


def test_ui_files_served(rx):
    import urllib.request
    body = urllib.request.urlopen(f"http://127.0.0.1:{rx.port}/").read().decode()
    assert "<script src=\"app.js\">" in body
    import re
    for src in re.findall(r'<(?:script src|link rel="stylesheet" href)="([^"]+)"', body):
        r = urllib.request.urlopen(f"http://127.0.0.1:{rx.port}/{src}")
        assert r.status == 200, src  # e.g. a file under the /ws prefix would reach the WebSocket handler
    js = urllib.request.urlopen(f"http://127.0.0.1:{rx.port}/catalog.js").read().decode()
    assert "Invalid key. Please try again." in js


def test_T81_pmt_version_change_ignored(rx, he):
    he.control(services={"101": {"add_audio_after_s": 4}})
    ws = start_playing(rx)
    rx.wait_record("DMX", "SECTION", timeout=15, table="PMT", version="1")
    s = state(ws)
    assert len(s["languages"]) == 2 and s["state"] == "PLAYING"  # components found at the start are kept
    assert len(ws.seen("audio.languages-changed")) == 1


def test_T85_buffer_deleted_on_change(rx):
    ws = start_playing(rx)
    ws.command("service.next", timeout=ZAP_TIMEOUT)
    rx.wait_record("MP", "MP_OP", op="close", result="ok")
    assert state(ws)["offset_s"] == 0
