#!/usr/bin/env python3
"""Simulated headend, ARCH-26 (design/api/headend-interface.md).

REST server (ARCH-20: GET /services, GET /epg?date=), RTSP 1.0 server and RTP
sender (ARCH-21), PAT/PMT/ECM generation, AES-128-GCM ECM encryption and
DVB-CISSA-style AES-128-CBC scrambling of the video and audio payloads.

The streams come from clear TS files (tools/make_test_media.sh). The headend
removes the PSI of the file, inserts its own PAT, PMT (with the CA descriptor)
and ECM every 500 ms, scrambles every video and audio packet and loops the
file with continuous PTS/DTS/PCR.

Test scenarios (section 8) are selected in the configuration and can be
changed at run time with POST /control (JSON), used by the integration tests.

Dependencies: Python 3.10+, cryptography, argon2-cffi.
"""
from __future__ import annotations

import argparse
import asyncio
import datetime as dt
import json
import os
import random
import socket
import struct
import sys
import time
from dataclasses import dataclass, field
from urllib.parse import urlparse, parse_qs

from argon2.low_level import Type, hash_secret_raw
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from cryptography.hazmat.primitives.ciphers.aead import AESGCM

TS = 188
CA_SYSTEM_ID = 0xF123
CISSA_IV = bytes.fromhex("00112233445566778899AABBCCDDEEFF")
PMT_PID = 0x1000
ECM_PID = 0x1FF0
REPEAT_S = 0.5


def log(*a):
    print(time.strftime("%H:%M:%S"), "HEADEND", *a, file=sys.stderr, flush=True)


# ---------------------------------------------------------------- MPEG-2 helpers

def crc32_mpeg2(data: bytes) -> int:
    crc = 0xFFFFFFFF
    for b in data:
        crc ^= b << 24
        for _ in range(8):
            crc = ((crc << 1) ^ 0x04C11DB7) if crc & 0x80000000 else (crc << 1)
            crc &= 0xFFFFFFFF
    return crc


def long_section(table_id: int, ext: int, body: bytes, version: int = 0, private: bool = False) -> bytes:
    length = 5 + len(body) + 4
    b1 = 0x80 | (0x00 if private else 0x00) | 0x30 | ((length >> 8) & 0x0F)
    head = bytes([table_id, b1, length & 0xFF, ext >> 8, ext & 0xFF, 0xC0 | (version << 1) | 1, 0, 0])
    s = head + body
    return s + struct.pack(">I", crc32_mpeg2(s))


def packetize_section(pid: int, section: bytes, cc: list) -> list[bytes]:
    """A section in TS packets (pointer_field 0, stuffing 0xFF)."""
    out = []
    payload = b"\x00" + section
    first = True
    while payload:
        chunk, payload = payload[:184], payload[184:]
        hdr = bytes([0x47, (0x40 if first else 0) | (pid >> 8), pid & 0xFF, 0x10 | (cc[0] & 0x0F)])
        cc[0] = (cc[0] + 1) & 0x0F
        out.append(hdr + chunk + b"\xFF" * (184 - len(chunk)))
        first = False
    return out


def lang_descriptor(lang: str) -> bytes:
    return bytes([0x0A, 4]) + lang.encode()[:3].ljust(3, b"u") + b"\x00"


def ca_descriptor(system_id: int, ca_pid: int) -> bytes:
    return bytes([0x09, 4, system_id >> 8, system_id & 0xFF, 0xE0 | (ca_pid >> 8), ca_pid & 0xFF])


# ---------------------------------------------------------------- source TS file

@dataclass
class Source:
    packets: list[bytes]
    video_pid: int
    audio: list[tuple[int, str]]  # (pid, language)
    pcr_pid: int
    duration_90k: int
    bitrate: float
    # Send time of each media packet in seconds from the start of the file: its
    # place in the file, whose packets (null packets included) the muxer laid
    # out at a constant rate, so that the buffer model of the stream holds.
    times: list[float] = field(default_factory=list)


def parse_source(path: str) -> Source:
    data = open(path, "rb").read()
    packets = [data[i:i + TS] for i in range(0, len(data) - TS + 1, TS) if data[i] == 0x47]
    # Find the PMT of the file (ffmpeg) to get the components.
    pmt_pid = None
    video, audio, pcr_pid = None, [], None
    for p in packets:
        pid = ((p[1] & 0x1F) << 8) | p[2]
        if pid == 0 and p[1] & 0x40 and pmt_pid is None:
            s = p[5:]
            n = ((s[1] & 0x0F) << 8) | s[2]
            prog = s[8:3 + n - 4]
            for i in range(0, len(prog), 4):
                if (prog[i] << 8 | prog[i + 1]) != 0:
                    pmt_pid = ((prog[i + 2] & 0x1F) << 8) | prog[i + 3]
        elif pmt_pid is not None and pid == pmt_pid and p[1] & 0x40:
            s = p[5:]
            n = ((s[1] & 0x0F) << 8) | s[2]
            pcr_pid = ((s[8] & 0x1F) << 8) | s[9]
            pil = ((s[10] & 0x0F) << 8) | s[11]
            i = 12 + pil
            end = 3 + n - 4
            while i + 5 <= end:
                st = s[i]
                epid = ((s[i + 1] & 0x1F) << 8) | s[i + 2]
                il = ((s[i + 3] & 0x0F) << 8) | s[i + 4]
                desc = s[i + 5:i + 5 + il]
                lang = "und"
                j = 0
                while j + 2 <= len(desc):
                    if desc[j] == 0x0A and desc[j + 1] >= 3:
                        lang = desc[j + 2:j + 5].decode(errors="replace")
                    j += 2 + desc[j + 1]
                if st == 0x1B:
                    video = epid
                elif st == 0x0F:
                    audio.append((epid, lang))
                i += 5 + il
            break
    if video is None or not audio:
        raise SystemExit(f"{path}: no H.264 video or AAC audio in the PMT")
    keep = {video, *(a for a, _ in audio)}
    media_idx = [i for i, p in enumerate(packets) if (((p[1] & 0x1F) << 8) | p[2]) in keep]
    media = [packets[i] for i in media_idx]
    # Duration from the PCR of the file.
    pcrs = []
    for idx, p in enumerate(packets):
        if p[3] & 0x20 and p[4] >= 7 and p[5] & 0x10:
            base = (p[6] << 25) | (p[7] << 17) | (p[8] << 9) | (p[9] << 1) | (p[10] >> 7)
            pcrs.append((idx, base))
    if len(pcrs) >= 2:
        (i0, b0), (i1, b1) = pcrs[0], pcrs[-1]
        dur = b1 - b0
        duration = dur * len(packets) // max(1, i1 - i0)
    else:
        duration = 90000 * 10
    bitrate = len(media) * TS * 8 * 90000 / duration
    per_packet = duration / 90000 / max(1, len(packets))
    times = [i * per_packet for i in media_idx]
    return Source(media, video, audio, pcr_pid or video, int(duration), bitrate, times)


def shift_timestamps(p: bytearray, offset: int):
    """Adds `offset` (90 kHz) to the PCR and to PTS/DTS of a PES start (clear packet)."""
    if offset == 0:
        return
    pos = 4
    if p[3] & 0x20:
        alen = p[4]
        if alen >= 7 and p[5] & 0x10:
            base = (p[6] << 25) | (p[7] << 17) | (p[8] << 9) | (p[9] << 1) | (p[10] >> 7)
            base = (base + offset) & ((1 << 33) - 1)
            p[6], p[7], p[8], p[9] = (base >> 25) & 0xFF, (base >> 17) & 0xFF, (base >> 9) & 0xFF, (base >> 1) & 0xFF
            p[10] = ((base & 1) << 7) | (p[10] & 0x7F)
        pos = 5 + alen
    if not (p[1] & 0x40) or not (p[3] & 0x10) or pos + 14 > TS:
        return
    if p[pos:pos + 3] != b"\x00\x00\x01":
        return
    flags = p[pos + 7] >> 6

    def upd(at):
        v = ((p[at] >> 1) & 7) << 30 | p[at + 1] << 22 | (p[at + 2] >> 1) << 15 | p[at + 3] << 7 | p[at + 4] >> 1
        v = (v + offset) & ((1 << 33) - 1)
        p[at] = (p[at] & 0xF1) | ((v >> 29) & 0x0E)
        p[at + 1] = (v >> 22) & 0xFF
        p[at + 2] = ((v >> 14) & 0xFE) | 1
        p[at + 3] = (v >> 7) & 0xFF
        p[at + 4] = ((v << 1) & 0xFE) | 1

    if flags & 2:
        upd(pos + 9)
    if flags == 3:
        upd(pos + 14)


def scramble(p: bytearray, cw: bytes):
    pos = 4
    if p[3] & 0x20:
        pos = 5 + p[4]
    if not (p[3] & 0x10) or pos >= TS:
        return
    n = (TS - pos) // 16 * 16
    if n:
        enc = Cipher(algorithms.AES(cw), modes.CBC(CISSA_IV)).encryptor()
        p[pos:pos + n] = enc.update(bytes(p[pos:pos + n])) + enc.finalize()
    p[3] = (p[3] & 0x3F) | 0x80  # transport_scrambling_control = 10


# ---------------------------------------------------------------- configuration

@dataclass
class ServiceCfg:
    service_id: int
    number: int
    name: str
    media: str
    # scenario switches (section 8)
    program_number: int | None = None  # wrong program_number in PAT/PMT
    two_programs: bool = False
    no_psi: bool = False
    no_ecm: bool = False
    no_video: bool = False
    no_audio: bool = False
    ca_system_id: int = CA_SYSTEM_ID
    bad_ecm_tag: bool = False
    wrong_cw: bool = False            # content scrambled with another control word
    refuse_setup: bool = False
    refuse_play: bool = False
    delay_setup_s: float = 0
    options_silent: bool = False
    no_rtp: bool = False
    drop_every: int = 0               # drop every n-th RTP packet
    pause_rtp_s: float = 0            # interruption: stop RTP for this time (set via /control)
    cw_change_on_restart: bool = False
    add_audio_after_s: float = 0      # new PMT version with an added audio stream
    rtsp_url: str | None = None       # override (e.g. "" for an empty URL)
    had_session: bool = False
    src: Source | None = None
    cw: bytes = b""


@dataclass
class Headend:
    subscriber_id: str
    seed: str
    salt: bytes
    kdf: dict
    host: str
    rest_port: int
    rtsp_port: int
    services: list[ServiceCfg]
    epg: list[dict] = field(default_factory=list)
    rest_mode: str = "ok"  # ok | fail | empty | invalid | delay
    epg_mode: str = "ok"
    rest_delay_s: float = 0
    hidden_services: set = field(default_factory=set)
    user_key: bytes = b""

    def svc(self, sid: int) -> ServiceCfg | None:
        return next((s for s in self.services if s.service_id == sid), None)


def derive_user_key(seed: str, salt: bytes, kdf: dict) -> bytes:
    return hash_secret_raw(seed.encode(), salt, time_cost=kdf.get("iterations", 2),
                           memory_cost=kdf.get("memory_kib", 19456), parallelism=kdf.get("parallelism", 1),
                           hash_len=16, type=Type.ID, version=19)


def load(path: str) -> Headend:
    c = json.load(open(path))
    base = os.path.dirname(os.path.abspath(path))
    svcs = []
    for s in c["services"]:
        media = s.pop("media")
        cfg = ServiceCfg(media=os.path.join(base, media) if not os.path.isabs(media) else media, **s)
        svcs.append(cfg)
    h = Headend(subscriber_id=str(c["subscriber_id"]), seed=c["seed"], salt=bytes.fromhex(c["salt"]),
                kdf=c.get("kdf", {}), host=c.get("host", "127.0.0.1"), rest_port=c["rest_port"],
                rtsp_port=c["rtsp_port"], services=svcs, epg=c.get("epg", []))
    h.user_key = derive_user_key(h.seed, h.salt, h.kdf)
    for s in h.services:
        s.src = parse_source(s.media)
        s.cw = os.urandom(16)
    return h


# ---------------------------------------------------------------- tables

def build_pat(s: ServiceCfg) -> bytes:
    pn = s.program_number if s.program_number is not None else s.service_id
    body = struct.pack(">HH", pn, 0xE000 | PMT_PID)
    if s.two_programs:
        body += struct.pack(">HH", pn + 1, 0xE000 | (PMT_PID + 1))
    return long_section(0x00, 1, body)


def build_pmt(s: ServiceCfg, version: int, extra_audio: bool) -> bytes:
    pn = s.program_number if s.program_number is not None else s.service_id
    src = s.src
    prog_info = ca_descriptor(s.ca_system_id, ECM_PID)
    body = struct.pack(">HH", 0xE000 | src.pcr_pid, 0xF000 | len(prog_info)) + prog_info
    if not s.no_video:
        body += struct.pack(">BHH", 0x1B, 0xE000 | src.video_pid, 0xF000)
    audio = [] if s.no_audio else list(src.audio)
    if extra_audio:
        audio.append((src.audio[-1][0] + 1, "deu"))
    for pid, lang in audio:
        d = lang_descriptor(lang)
        body += struct.pack(">BHH", 0x0F, 0xE000 | pid, 0xF000 | len(d)) + d
    return long_section(0x02, pn, body, version=version)


def build_ecm(h: Headend, s: ServiceCfg) -> bytes:
    nonce = os.urandom(12)
    aad = struct.pack(">HHB", CA_SYSTEM_ID, s.service_id, 0)
    ct = AESGCM(h.user_key).encrypt(nonce, s.cw, aad)  # ciphertext || tag
    if s.bad_ecm_tag:
        ct = ct[:-1] + bytes([ct[-1] ^ 0xFF])
    body = bytes([0]) + nonce + ct
    return long_section(0x80, s.service_id, body)


# ---------------------------------------------------------------- RTP sender

class Stream:
    """One RTP stream of a session (PLAY until TEARDOWN)."""

    def __init__(self, h: Headend, s: ServiceCfg, dest: tuple[str, int]):
        self.h, self.s, self.dest = h, s, dest
        self.task: asyncio.Task | None = None
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

    def start(self):
        self.task = asyncio.get_running_loop().create_task(self.run())

    def stop(self):
        if self.task:
            self.task.cancel()
        self.sock.close()

    async def run(self):
        h, s = self.h, self.s
        src = s.src
        cw_scramble = os.urandom(16) if s.wrong_cw else s.cw
        ecm = build_ecm(h, s)  # the same ECM (nonce and ciphertext) every 500 ms
        cc_pat, cc_pmt, cc_ecm = [0], [0], [0]
        seq = random.randrange(65536)
        ssrc = random.getrandbits(32)
        start = time.monotonic()
        last_s = 0.0
        next_psi = 0.0
        loop_no = 0
        idx = 0
        group: list[bytes] = []
        rtp_count = 0
        pmt_version = 0
        extra_audio = False
        try:
            while True:
                now_s = loop_no * src.duration_90k / 90000 + src.times[idx]
                if s.add_audio_after_s and not extra_audio and now_s >= s.add_audio_after_s:
                    extra_audio, pmt_version = True, 1
                if now_s >= next_psi:
                    next_psi += REPEAT_S
                    if not s.no_psi:
                        group += packetize_section(0, build_pat(s), cc_pat)
                        group += packetize_section(PMT_PID, build_pmt(s, pmt_version, extra_audio), cc_pmt)
                    if not s.no_ecm:
                        group += packetize_section(ECM_PID, ecm, cc_ecm)
                p = bytearray(src.packets[idx])
                shift_timestamps(p, loop_no * src.duration_90k)
                scramble(p, cw_scramble)
                group.append(bytes(p))
                last_s = now_s
                idx += 1
                if idx == len(src.packets):
                    idx, loop_no = 0, loop_no + 1
                while len(group) >= 7:
                    payload, group = b"".join(group[:7]), group[7:]
                    ts90 = int((time.monotonic() - start) * 90000) & 0xFFFFFFFF
                    hdr = struct.pack(">BBHII", 0x80, 33, seq, ts90, ssrc)
                    seq = (seq + 1) & 0xFFFF
                    rtp_count += 1
                    if s.pause_rtp_s > 0:
                        pause, s.pause_rtp_s = s.pause_rtp_s, 0
                        log(f"svc {s.service_id}: RTP paused for {pause} s")
                        await asyncio.sleep(pause)
                        start += pause
                    if s.drop_every and rtp_count % s.drop_every == 0:
                        continue
                    if not s.no_rtp:
                        try:
                            self.sock.sendto(hdr + payload, self.dest)
                        except OSError:
                            pass
                    due = start + last_s
                    delay = due - time.monotonic()
                    if delay > 0.002:
                        await asyncio.sleep(delay)
        except asyncio.CancelledError:
            pass


# ---------------------------------------------------------------- RTSP server

class Rtsp:
    def __init__(self, h: Headend):
        self.h = h
        self.sessions: dict[str, tuple[ServiceCfg, tuple[str, int], Stream | None]] = {}

    async def handle(self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter):
        peer = writer.get_extra_info("peername")[0]
        try:
            while True:
                head = await reader.readuntil(b"\r\n\r\n")
                lines = head.decode(errors="replace").split("\r\n")
                method, url, _ = (lines[0].split(" ") + ["", "", ""])[:3]
                hdr = {}
                for ln in lines[1:]:
                    if ":" in ln:
                        k, v = ln.split(":", 1)
                        hdr[k.strip().lower()] = v.strip()
                resp = await self.request(method, url, hdr, peer)
                if resp is None:
                    continue  # no answer (silent OPTIONS)
                writer.write(resp.encode())
                await writer.drain()
        except (asyncio.IncompleteReadError, ConnectionError, asyncio.LimitOverrunError):
            pass
        finally:
            writer.close()

    def find_service(self, url: str) -> ServiceCfg | None:
        try:
            sid = int(urlparse(url).path.rstrip("/").split("/")[-1])
        except ValueError:
            return None
        return self.h.svc(sid)

    async def request(self, method, url, hdr, peer) -> str | None:
        cseq = hdr.get("cseq", "0")
        sess_id = hdr.get("session", "").split(";")[0]

        def rsp(code, text, extra=""):
            return f"RTSP/1.0 {code} {text}\r\nCSeq: {cseq}\r\n{extra}\r\n"

        log(method, url, f"session={sess_id or '-'}")
        if method == "OPTIONS":
            if sess_id in self.sessions and self.sessions[sess_id][0].options_silent:
                return None
            return rsp(200, "OK", "Public: OPTIONS, SETUP, PLAY, TEARDOWN\r\n")
        if method == "SETUP":
            s = self.find_service(url)
            if s is None:
                return rsp(404, "Not Found")
            if hdr.get("x-subscriber-id") != self.h.subscriber_id:
                return rsp(403, "Forbidden")
            if s.delay_setup_s:
                await asyncio.sleep(s.delay_setup_s)
            if s.refuse_setup:
                return rsp(503, "Service Unavailable")
            tr = hdr.get("transport", "")
            port = None
            for part in tr.split(";"):
                if part.startswith("client_port="):
                    port = int(part.split("=")[1].split("-")[0])
            if port is None:
                return rsp(461, "Unsupported Transport")
            if s.cw_change_on_restart and s.had_session:
                s.cw = os.urandom(16)  # stream restarted with another control word
            s.had_session = True
            sid = "%08X" % random.getrandbits(32)
            self.sessions[sid] = (s, (peer, port), None)
            return rsp(200, "OK", f"Session: {sid};timeout=60\r\nTransport: {tr};server_port=6000-6001\r\n")
        if sess_id not in self.sessions:
            return rsp(454, "Session Not Found")
        s, dest, stream = self.sessions[sess_id]
        if method == "PLAY":
            if s.refuse_play:
                return rsp(503, "Service Unavailable")
            if stream is None:
                stream = Stream(self.h, s, dest)
                stream.start()
                self.sessions[sess_id] = (s, dest, stream)
            return rsp(200, "OK", f"Session: {sess_id}\r\n")
        if method == "TEARDOWN":
            if stream:
                stream.stop()
            del self.sessions[sess_id]
            return rsp(200, "OK", f"Session: {sess_id}\r\n")
        return rsp(405, "Method Not Allowed")

    def stop_all(self):
        for s, _, st in self.sessions.values():
            if st:
                st.stop()
        self.sessions.clear()


# ---------------------------------------------------------------- REST server (+ /control)

class Rest:
    def __init__(self, h: Headend, rtsp: Rtsp):
        self.h, self.rtsp = h, rtsp

    def services_json(self) -> str:
        out = []
        for s in self.h.services:
            if s.service_id in self.h.hidden_services:
                continue
            url = s.rtsp_url if s.rtsp_url is not None else \
                f"rtsp://{self.h.host}:{self.h.rtsp_port}/svc/{s.service_id}"
            out.append({"service_id": s.service_id, "number": s.number, "name": s.name, "rtsp_url": url})
        return json.dumps(out)

    def epg_json(self, date: str) -> str:
        try:
            day = dt.date.fromisoformat(date)
        except ValueError:
            return "[]"
        tz = dt.datetime.now().astimezone().tzinfo
        d0 = dt.datetime.combine(day, dt.time(), tz)
        d1 = d0 + dt.timedelta(days=1)
        out = []
        for e in self.epg_events(day):
            st = dt.datetime.fromisoformat(e["start"])
            if st < d1 and st + dt.timedelta(seconds=e["duration_s"]) > d0:
                out.append(e)
        return json.dumps(out)

    def epg_events(self, day: dt.date) -> list[dict]:
        if self.h.epg:
            return self.h.epg
        # Generated: 30-minute events around the clock for every service.
        tz = dt.datetime.now().astimezone().tzinfo
        out = []
        for s in self.h.services:
            t = dt.datetime.combine(day - dt.timedelta(days=1), dt.time(23, 0), tz)
            end = t + dt.timedelta(days=1, hours=2)
            n = 0
            while t < end:
                out.append({"service_id": s.service_id, "title": f"{s.name} {t:%H:%M}",
                            "start": t.isoformat(), "duration_s": 1800,
                            "description": f"Programme {n} of {s.name}."})
                t += dt.timedelta(minutes=30)
                n += 1
        return out

    async def handle(self, reader, writer):
        try:
            head = await reader.readuntil(b"\r\n\r\n")
            lines = head.decode(errors="replace").split("\r\n")
            method, target = lines[0].split(" ")[:2]
            length = 0
            for ln in lines[1:]:
                if ln.lower().startswith("content-length:"):
                    length = int(ln.split(":")[1])
            body = await reader.readexactly(length) if length else b""
            status, out = await self.route(method, target, body)
            data = out.encode()
            writer.write(f"HTTP/1.1 {status} X\r\nContent-Type: application/json\r\n"
                         f"Content-Length: {len(data)}\r\nConnection: close\r\n\r\n".encode() + data)
            await writer.drain()
        except Exception as e:  # noqa: BLE001
            log("REST error", e)
        finally:
            writer.close()

    async def route(self, method, target, body) -> tuple[int, str]:
        u = urlparse(target)
        if method == "POST" and u.path == "/control":
            return 200, json.dumps(self.control(json.loads(body or b"{}")))
        if method != "GET":
            return 405, "{}"
        mode = self.h.rest_mode if u.path == "/services" else self.h.epg_mode
        if mode == "delay":
            await asyncio.sleep(self.h.rest_delay_s)
        if mode == "fail":
            return 500, "{}"
        if mode == "invalid":
            return 200, "{not json"
        if u.path == "/services":
            return 200, "[]" if mode == "empty" else self.services_json()
        if u.path == "/epg":
            return 200, "[]" if mode == "empty" else self.epg_json(parse_qs(u.query).get("date", [""])[0])
        return 404, "{}"

    def control(self, c: dict) -> dict:
        """Run-time scenario switches for the integration tests."""
        h = self.h
        for k in ("rest_mode", "epg_mode", "rest_delay_s"):
            if k in c:
                setattr(h, k, c[k])
        if "hide" in c:
            h.hidden_services = set(c["hide"])
        if "renumber" in c:  # {"service_id": number}
            for sid, num in c["renumber"].items():
                h.svc(int(sid)).number = num
        for sid, opts in c.get("services", {}).items():
            s = h.svc(int(sid))
            for k, v in opts.items():
                setattr(s, k, v)
        if c.get("teardown_all"):
            self.rtsp.stop_all()
        log("control", c)
        return {"ok": True, "sessions": len(self.rtsp.sessions)}


async def main_async(h: Headend):
    rtsp = Rtsp(h)
    rest = Rest(h, rtsp)
    s1 = await asyncio.start_server(rtsp.handle, "0.0.0.0", h.rtsp_port)
    s2 = await asyncio.start_server(rest.handle, "0.0.0.0", h.rest_port)
    log(f"REST :{h.rest_port}, RTSP :{h.rtsp_port}, services",
        [(s.service_id, s.src.video_pid, s.src.audio) for s in h.services])
    print("READY", flush=True)
    async with s1, s2:
        await asyncio.gather(s1.serve_forever(), s2.serve_forever())


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("config")
    a = ap.parse_args()
    try:
        asyncio.run(main_async(load(a.config)))
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
