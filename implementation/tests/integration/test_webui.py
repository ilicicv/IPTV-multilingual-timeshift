"""Web UI tests (ARCH-01) in WebKitGTK 4.1 (the runtime of the Native Shell):
the page is loaded from a headless receiver in an offscreen GTK window; key
presses are DOM keydown events; the DOM is checked. Needs a display
(DISPLAY), PyGObject with Gtk 3.0 and WebKit2 4.1."""
from __future__ import annotations

import json
import os
import time

import pytest

from rxtest import SEED, Headend, Receiver

gi = pytest.importorskip("gi")
if not os.environ.get("DISPLAY") and not os.environ.get("WAYLAND_DISPLAY"):
    pytest.skip("no display", allow_module_level=True)
gi.require_version("Gtk", "3.0")
gi.require_version("WebKit2", "4.1")
from gi.repository import GLib, Gtk, WebKit2  # noqa: E402


class Page:
    def __init__(self, url):
        self.win = Gtk.OffscreenWindow()
        self.win.set_default_size(1280, 720)
        self.view = WebKit2.WebView()
        self.win.add(self.view)
        self.win.show_all()
        self.loaded = False
        self.view.connect("load-changed", lambda v, e: setattr(self, "loaded", e == WebKit2.LoadEvent.FINISHED))
        self.view.load_uri(url)
        self.pump_until(lambda: self.loaded, 10)

    def pump(self, seconds):
        end = time.time() + seconds
        ctx = GLib.MainContext.default()
        while time.time() < end:
            ctx.iteration(False)
            time.sleep(0.005)

    def pump_until(self, cond, timeout):
        end = time.time() + timeout
        ctx = GLib.MainContext.default()
        while time.time() < end:
            ctx.iteration(False)
            if cond():
                return True
            time.sleep(0.005)
        raise AssertionError("timeout")

    def js(self, code):
        box = {}

        def done(v, res):
            try:
                box["v"] = json.loads(v.evaluate_javascript_finish(res).to_string())
            except Exception as e:  # noqa: BLE001
                box["e"] = e

        self.view.evaluate_javascript(f"JSON.stringify((function(){{ {code} }})())", -1, None, None, None, done)
        self.pump_until(lambda: box, 5)
        if "e" in box:
            raise box["e"]
        return box["v"]

    def key(self, *keys):
        for k in keys:
            self.js(f"document.dispatchEvent(new KeyboardEvent('keydown', {{key: {json.dumps(k)}}})); return 0;")
            self.pump(0.02)

    def text(self, sel):
        return self.js(f"const e = document.querySelector({json.dumps(sel)}); return e ? e.textContent : null;")

    def visible(self, sel):
        return self.js(f"const e = document.querySelector({json.dumps(sel)}); "
                       "return !!e && !e.classList.contains('hidden');")

    def wait(self, code, timeout=20):
        self.pump_until(lambda: self.js(code), timeout)

    def close(self):
        self.win.destroy()


@pytest.fixture
def env():
    he = Headend()
    rx = Receiver(he)
    page = Page(f"http://127.0.0.1:{rx.port}/#token={rx.token}")
    yield he, rx, page
    page.close()
    rx.stop()
    he.stop()


def vis(sel):
    return f"const e = document.querySelector('{sel}'); return !!e && !e.classList.contains('hidden');"


def test_ui_key_dialog_start_and_playback(env):
    he, rx, p = env
    # T-01: the key dialog opens at start.
    p.wait(vis("#key-dialog"), 10)
    # T-02, T-95, T-99: masked input, Tab shows, Backspace deletes, other keys ignored.
    p.key("A", "b", "1", "%", "ArrowUp")
    assert p.text("#key-dialog .value") == "\u2022" * 3
    p.key("Tab")
    assert p.text("#key-dialog .value") == "Ab1"
    p.key("Backspace")
    assert p.text("#key-dialog .value") == "Ab"
    # T-03: invalid form.
    p.key("Enter")
    p.wait("return document.querySelector('#key-dialog .error').textContent === 'Invalid key.';", 5)
    assert p.text("#key-dialog .value") == ""  # the field is cleared after sending
    p.key(*SEED, "Enter")
    # T-05, T-22: the first picture closes the dialog and shows the banner.
    p.wait("return document.querySelector('#key-dialog').classList.contains('hidden');", 30)
    assert p.visible("#banner")
    assert p.text("#banner .name") == "News One" and p.text("#banner .number") == "1"
    assert p.text("#banner .event.current .title").startswith("News One")
    assert SEED not in rx.log()

    # T-08: K during playback.
    p.key("k")
    p.wait("return document.querySelector('#notification').textContent === "
           "'Key entry is not available during playback.';", 5)

    # T-41: volume indicator.
    p.key("ArrowUp")
    p.wait("return document.querySelector('#volume .label').textContent === 'Volume 25';", 5)

    # T-49: language list with names; Esc closes (T-67).
    p.key("a")
    assert p.visible("#languages")
    assert p.js("return [...document.querySelectorAll('#languages li')].map(l => l.textContent);") == \
        ["English", "Serbian"]
    p.key("Escape")
    assert not p.visible("#languages")

    # T-20, T-21, T-66: channel list, arrows move inside, Enter selects.
    p.key("Enter")
    assert p.visible("#channel-list")
    p.key("ArrowDown", "ArrowDown", "Enter")
    assert not p.visible("#channel-list")
    p.wait("return document.querySelector('#banner .name').textContent === 'Film Three';", 20)
    # T-98: untagged audio shown as Unknown.
    p.key("a")
    assert p.js("return [...document.querySelectorAll('#languages li')].map(l => l.textContent);") == ["Unknown"]
    p.key("Escape")

    # T-45, T-46: guide with one row per service and event details.
    p.key("g")
    p.wait("return document.querySelectorAll('#guide .row').length === 3;", 5)
    assert p.text("#guide .details .title")
    p.key("Escape")
    assert not p.visible("#guide")

    # T-26, T-37: pause shows -mm:ss; T-38: L shows LIVE.
    p.pump(3)
    p.key("p")
    p.wait("return /^-\\d\\d:\\d\\d$/.test(document.querySelector('#timeshift .offset').textContent) && "
           "!document.querySelector('#timeshift').classList.contains('hidden');", 5)
    p.key("l")
    p.wait("return document.querySelector('#timeshift .offset').textContent === 'LIVE';", 5)


def test_ui_error_message_and_rejected_key(env):
    he, rx, p = env
    p.wait(vis("#key-dialog"), 10)
    he.control(services={"101": {"bad_ecm_tag": True}})
    p.key(*SEED, "Enter")
    # T-09: key rejected, dialog with the red message.
    p.wait("return document.querySelector('#key-dialog .error').textContent === 'Invalid key. Please try again.';",
           30)
    # T-11: Esc closes; T-96: K opens it again.
    p.key("Escape")
    assert not p.visible("#key-dialog")
    p.key("k")
    p.wait(vis("#key-dialog"), 5)
    he.control(services={"101": {"bad_ecm_tag": False, "refuse_setup": True}})
    p.key(*SEED, "Enter")
    # T-61, T-62: start failure message in the centre until the next action.
    p.wait("return document.querySelector('#message .text').textContent === 'The service cannot be started.';", 30)
    p.pump(1)
    assert p.visible("#message") and not p.visible("#key-dialog")
    he.control(services={"101": {"refuse_setup": False}})
    p.key("ArrowRight")
    p.wait("return document.querySelector('#message').classList.contains('hidden');", 5)
