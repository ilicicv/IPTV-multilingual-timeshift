"""Support for the integration tests: simulated headend, headless receiver,
minimal WebSocket client (RFC 6455, stdlib only) and log helpers."""
from __future__ import annotations

import base64
import json
import os
import queue
import re
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BUILD = os.environ.get("RX_BUILD_DIR", os.path.join(ROOT, "build"))
MEDIA = os.path.join(BUILD, "media")
SEED = "Abcdefgh12345678"
SALT = "8f1c2a7d9e3b4c5a6f708192a3b4c5d6"


def tz_midnight_in(seconds: int) -> str:
    """POSIX TZ whose local midnight is `seconds` from now (to reach the
    midnight download of ARCH-20 in a test)."""
    import time as _t
    utc = int(_t.time()) % 86400
    off = (utc - (86400 - seconds)) % 86400
    return "RXT+%02d:%02d:%02d" % (off // 3600, off % 3600 // 60, off % 60)


def free_port() -> int:
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


# ---------------------------------------------------------------- headend

class Headend:
    def __init__(self, services=None, **extra):
        self.rest_port, self.rtsp_port = free_port(), free_port()
        self.dir = tempfile.mkdtemp(prefix="rx-he-")
        services = services or [
            {"service_id": 101, "number": 1, "name": "News One", "media": os.path.join(MEDIA, "svc101.ts")},
            {"service_id": 102, "number": 2, "name": "Sport Two", "media": os.path.join(MEDIA, "svc102.ts")},
            {"service_id": 103, "number": 3, "name": "Film Three", "media": os.path.join(MEDIA, "svc103.ts")},
        ]
        cfg = {"subscriber_id": "12345", "seed": SEED, "salt": SALT, "host": "127.0.0.1",
               "rest_port": self.rest_port, "rtsp_port": self.rtsp_port, "services": services, **extra}
        self.cfg_path = os.path.join(self.dir, "headend.json")
        json.dump(cfg, open(self.cfg_path, "w"))
        self.log_path = os.path.join(self.dir, "headend.log")
        self.proc = subprocess.Popen([sys.executable, os.path.join(ROOT, "headend", "headend.py"), self.cfg_path],
                                     stdout=subprocess.PIPE, stderr=open(self.log_path, "w"), text=True)
        line = self.proc.stdout.readline()
        if "READY" not in line:
            raise RuntimeError("headend did not start: " + open(self.log_path).read())

    def control(self, **c) -> dict:
        req = urllib.request.Request(f"http://127.0.0.1:{self.rest_port}/control", data=json.dumps(c).encode(),
                                     method="POST")
        return json.loads(urllib.request.urlopen(req, timeout=5).read())

    def stop(self):
        self.proc.terminate()
        try:
            self.proc.wait(5)
        except subprocess.TimeoutExpired:
            self.proc.kill()


# ---------------------------------------------------------------- receiver

class Receiver:
    def __init__(self, headend: Headend, test_build=True, extra_config=None, env=None):
        self.port = free_port()
        self.dir = tempfile.mkdtemp(prefix="rx-rcv-")
        cfg = {"subscriber_id": "12345", "kdf": {"salt_hex": SALT},
               "rest_base_url": f"http://127.0.0.1:{headend.rest_port}", "http_port": self.port}
        if extra_config:
            cfg.update(extra_config)
        self.cfg_path = os.path.join(self.dir, "receiver.json")
        json.dump(cfg, open(self.cfg_path, "w"))
        self.log_path = os.path.join(self.dir, "receiver.log")
        exe = os.path.join(BUILD, "rx_receiver_test" if test_build else "rx_receiver")
        self.proc = subprocess.Popen([exe, "--config", self.cfg_path, "--log", self.log_path, "--headless"],
                                     stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True,
                                     env={**os.environ, "ASAN_OPTIONS": "detect_leaks=0", **(env or {})})
        line = self.proc.stdout.readline()
        m = re.search(r"#token=([0-9a-f]{32})", line)
        if not m:
            raise RuntimeError("receiver did not start: " + self.log())
        self.token = m.group(1)
        self.origin = f"http://127.0.0.1:{self.port}"

    def log(self) -> str:
        try:
            return open(self.log_path).read()
        except OSError:
            return ""

    def records(self, module: str, record: str) -> list[dict]:
        out = []
        for ln in self.log().splitlines():
            parts = ln.split(" ")
            if len(parts) >= 3 and parts[1] == module and parts[2] == record:
                d = {"t": float(parts[0])}
                for kv in parts[3:]:
                    if "=" in kv:
                        k, v = kv.split("=", 1)
                        d[k] = v
                out.append(d)
        return out

    def wait_record(self, module, record, timeout=10.0, **match) -> dict:
        end = time.time() + timeout
        while time.time() < end:
            for r in self.records(module, record):
                if all(r.get(k) == str(v) for k, v in match.items()):
                    return r
            time.sleep(0.05)
        raise AssertionError(f"no {module} {record} {match} within {timeout} s")

    def connect(self, auth=True) -> "Ws":
        ws = Ws(self.port, self.origin)
        if auth:
            r = ws.command("session.auth", token=self.token)
            assert r["payload"]["success"], r
        return ws

    def stop(self, sig=True) -> int:
        if self.proc.poll() is None:
            self.proc.terminate()
        try:
            return self.proc.wait(10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            return -9


# ---------------------------------------------------------------- WebSocket client

class WsClosed(Exception):
    pass


class Ws:
    def __init__(self, port: int, origin: str | None, path="/ws"):
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=5)
        key = base64.b64encode(os.urandom(16)).decode()
        req = (f"GET {path} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
               f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n")
        if origin:
            req += f"Origin: {origin}\r\n"
        self.sock.sendall((req + "\r\n").encode())
        head = b""
        while b"\r\n\r\n" not in head:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise WsClosed("handshake refused")
            head += chunk
        status = head.split(b"\r\n")[0]
        if b" 101 " not in status:
            raise WsClosed(status.decode())
        self.buf = head.split(b"\r\n\r\n", 1)[1]
        self.q: queue.Queue = queue.Queue()
        self.closed = False
        self.n = 0
        self.all: list[dict] = []
        self.backlog: list[dict] = []
        threading.Thread(target=self._reader, daemon=True).start()

    def _recv(self, n):
        while len(self.buf) < n:
            c = self.sock.recv(65536)
            if not c:
                raise WsClosed()
            self.buf += c
        d, self.buf = self.buf[:n], self.buf[n:]
        return d

    def _reader(self):
        try:
            self.sock.settimeout(None)
            while True:
                b0, b1 = self._recv(2)
                ln = b1 & 0x7F
                if ln == 126:
                    ln = struct.unpack(">H", self._recv(2))[0]
                elif ln == 127:
                    ln = struct.unpack(">Q", self._recv(8))[0]
                data = self._recv(ln)
                op = b0 & 0x0F
                if op == 8:
                    break
                if op == 1:
                    m = json.loads(data.decode())
                    self.all.append(m)
                    self.q.put(m)
        except (WsClosed, OSError):
            pass
        self.closed = True
        self.q.put(None)

    def send(self, obj):
        data = json.dumps(obj).encode()
        mask = os.urandom(4)
        hdr = bytes([0x81])
        if len(data) < 126:
            hdr += bytes([0x80 | len(data)])
        else:
            hdr += bytes([0x80 | 126]) + struct.pack(">H", len(data))
        self.sock.sendall(hdr + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))

    def send_command(self, type_, **payload) -> str:
        self.n += 1
        cid = f"c-{self.n}"
        self.send({"id": cid, "type": type_, "payload": payload})
        return cid

    def next(self, timeout=10.0):
        m = self.q.get(timeout=timeout)
        if m is None:
            self.q.put(None)
            raise WsClosed()
        return m

    def wait(self, pred, timeout=10.0) -> dict:
        """First matching message, also among those received earlier and not
        yet matched (messages that do not match stay for later waits)."""
        for i, m in enumerate(self.backlog):
            if pred(m):
                return self.backlog.pop(i)
        end = time.time() + timeout
        while True:
            left = end - time.time()
            if left <= 0:
                raise AssertionError("timeout waiting for message")
            try:
                m = self.next(left)
            except queue.Empty:
                raise AssertionError("timeout waiting for message") from None
            if pred(m):
                return m
            self.backlog.append(m)

    def completed(self, cid, timeout=10.0) -> dict:
        return self.wait(lambda m: m["id"] == cid and m["type"] == "completed", timeout)

    def command(self, type_, timeout=10.0, **payload) -> dict:
        return self.completed(self.send_command(type_, **payload), timeout)

    def event(self, type_, timeout=10.0, **match) -> dict:
        return self.wait(lambda m: m["type"] == type_ and
                         all(m["payload"].get(k) == v for k, v in match.items()), timeout)

    def seen(self, type_, **match) -> list[dict]:
        return [m for m in self.all if m["type"] == type_ and
                all(m["payload"].get(k) == v for k, v in match.items())]

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass
