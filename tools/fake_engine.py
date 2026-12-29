#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Hopstone contributors
#
# SPDX-License-Identifier: GPL-3.0-only
"""A stand-in for quickshare-engine that plays a scripted transfer.

It speaks docs/PROTOCOL.md without touching any radio or saving any file, so the
UI can be tried on a desktop:

    QUICKSHARE_ENGINE=tools/fake_engine.py FAKE_SCENARIO=happy hopstone

Environment:
    FAKE_SCENARIO  one of SCENARIOS below (default: happy)
    FAKE_SPEED     how many times faster than normal to play (default: 1)
    FAKE_LOG       append every command received to this file, one per line
"""

import heapq
import itertools
import json
import os
import queue
import socket
import sys
import threading
import time

SCENARIOS = (
    "happy",
    "declined",
    "disconnect",
    "needs_wifi",
    "no_space",
    "text",
    "link",
    "wifi_login",
    "many_devices",
    "many_files",
    "hostile_names",
    "crash",
    "silent",
    "bluetooth_off",
    "no_lan",
    "bluetooth_device",
    "sender_cancels",
    "busy",
    "not_found",
    "internal",
    "startup_error",
)
FAILURES = {
    "disconnect": ("disconnected", 0.45),
    "needs_wifi": ("needs_wifi", 0.0),
    "no_space": ("no_space", 0.0),
    "busy": ("busy", None),
    "not_found": ("not_found", None),
    "internal": ("internal", 0.2),
}
TRANSFER_SECONDS = 6.0
PIN = "4821"
LONG = "Final_report_on_the_Ångström_expedition_corrected_and_approved_version_2026"


def raw(data):
    """Text that is written back as exactly these bytes, valid UTF-8 or not."""
    return data.decode("utf-8", "surrogateescape")


HOSTILE_DEVICES = [
    ("h1", "\u202egpj.exe\u202c Pixel\nsecond line\t\x07\x1b[31m"),
    ("h2", "Zoë Brontë's phone with an extremely long name that never seems to end " * 6),
    ("h3", raw(b"Bad bytes \xff\xfe\xc3 end")),
    ("h4", "\ue184 Trusted \u200b\u200d\u2066device\u2069"),
    ("h5", "\n\r\t"),
    ("h6", "Z" + "\u0301" * 60 + "text #ff0000 red# %s %n"),
]
HOSTILE_FILES = [
    "../../../../etc/passwd",
    "photo\u202egpj.sh",
    "line\nbreak.txt",
    "x" * 5000 + ".txt",
    raw(b"\xff\xfe.bin"),
    "",
]


class FakeEngine:
    def __init__(self, scenario, speed):
        self.scenario = scenario
        self.speed = speed
        self.inbox = queue.Queue()
        self.timers = []
        self.order = itertools.count()
        self.name = ""
        for c in socket.gethostname().strip():
            if ord(c) < 32 or 127 <= ord(c) <= 159:
                continue
            encoded = c.encode("utf-8", "replace")
            if len(self.name.encode("utf-8")) + len(encoded) > 32:
                break
            self.name += encoded.decode("utf-8")
        self.name = self.name or "Cardputer"
        self.download_dir = os.path.join(os.environ.get("HOME", "/tmp"), "Downloads", "Hopstone")
        self.discovering = 0
        self.visible = 0
        self.devices = {}
        self.active = None
        self.incoming = 0
        self.offered = {}
        self.log = open(os.environ["FAKE_LOG"], "ab", 0) if os.environ.get("FAKE_LOG") else None

    # -- plumbing ---------------------------------------------------------

    def emit(self, event, **fields):
        message = {"backend": "quickshare", "event": event, **fields}
        line = json.dumps(message, ensure_ascii=False, separators=(",", ":")) + "\n"
        sys.stdout.buffer.write(line.encode("utf-8", "surrogateescape"))
        sys.stdout.buffer.flush()

    def later(self, seconds, action):
        heapq.heappush(self.timers, (time.monotonic() + seconds / self.speed, next(self.order), action))

    def read_input(self):
        for line in sys.stdin.buffer:
            self.inbox.put(line)
        self.inbox.put(None)

    def run(self):
        threading.Thread(target=self.read_input, daemon=True).start()
        print(f"fake engine: scenario {self.scenario}", file=sys.stderr, flush=True)
        self.later(0.4, self.start)
        while True:
            timeout = max(0.0, self.timers[0][0] - time.monotonic()) if self.timers else None
            try:
                line = self.inbox.get(timeout=timeout)
            except queue.Empty:
                heapq.heappop(self.timers)[2]()
                continue
            if line is None:
                return
            if self.log:
                self.log.write(line)
            if self.scenario == "silent":
                continue
            try:
                command = json.loads(line)
            except ValueError:
                self.emit("error", code="bad_command", message="Not JSON")
                continue
            if command.get("cmd") == "quit":
                return
            handler = getattr(self, "do_" + str(command.get("cmd")), None)
            if handler:
                handler(command)

    # -- startup ----------------------------------------------------------

    def start(self):
        if self.scenario == "silent":
            return
        if self.scenario == "startup_error":
            self.emit("error", code="startup", message="No Bluetooth adapter was found")
            sys.exit(1)
        self.emit_ready()
        shared = self.scenario != "no_lan"
        self.emit(
            "network",
            wifi="Café Zoë 2.4" if shared else None,
            lan=shared,
            bluetooth=self.scenario != "bluetooth_off",
        )
        # Unknown messages must be ignored.
        self.emit("weather", sunny=True)
        if self.scenario == "bluetooth_off":
            self.emit("error", code="bluetooth_off", message="Bluetooth is off")

    def emit_ready(self):
        self.emit("ready", protocol=1, name=self.name, download_dir=self.download_dir)

    def do_configure(self, command):
        if self.active:
            self.emit("error", code="bad_command", message="A transfer is running")
            return
        self.name = command.get("name", self.name)
        self.download_dir = command.get("download_dir", self.download_dir)
        self.emit_ready()

    # -- finding devices ---------------------------------------------------

    def do_discover(self, command):
        self.discovering += 1
        if not command.get("on"):
            self.devices = {}
            return
        found = [("d1", "Zoë's Pixel 8", "phone", "wifi"), ("d2", "Galaxy Tab S9", "tablet", "wifi")]
        if self.scenario in ("needs_wifi", "bluetooth_device"):
            found = [("d1", "Zoë's Pixel 8", "phone", "bluetooth")]
        elif self.scenario == "many_devices":
            kinds = ("phone", "tablet", "laptop", "unknown")
            found = [
                (f"d{i}", f"Zoë's phone {i}", kinds[i % 4], "wifi" if i % 3 else "bluetooth") for i in range(1, 41)
            ]
        elif self.scenario == "hostile_names":
            found = [(key, name, "phone", "wifi") for key, name in HOSTILE_DEVICES]
        elif self.scenario == "bluetooth_off":
            found = []
        turn = self.discovering
        delay = 0.05 if len(found) > 10 else 0.5
        for index, device in enumerate(found):
            self.later(1.0 + index * delay, lambda device=device: self.find(turn, device))
        if self.scenario == "many_devices":
            self.later(5.0, lambda: self.lose(turn, "d3"))

    def find(self, turn, device):
        if turn != self.discovering:
            return
        self.devices[device[0]] = device[1]
        self.emit("device", id=device[0], name=device[1], kind=device[2], via=device[3])

    def lose(self, turn, key):
        if turn == self.discovering and self.devices.pop(key, None):
            self.emit("gone", id=key)

    # -- sending -----------------------------------------------------------

    def do_send(self, command):
        transfer = command["transfer"]
        if self.active:
            self.finish(transfer, "send", "failed", "busy")
            return
        if command["device"] not in self.devices:
            self.finish(transfer, "send", "failed", "not_found")
            return
        self.active = transfer
        total = sum(os.path.getsize(path) for path in command["files"] if os.path.exists(path))
        reason, _ = FAILURES.get(self.scenario, (None, None))
        if reason in ("busy", "not_found"):
            self.later(0.5, lambda: self.finish(transfer, "send", "failed", reason))
            return
        self.later(0.8, lambda: self.if_active(transfer, lambda: self.emit("waiting", transfer=transfer, pin=PIN)))
        if self.scenario == "declined":
            self.later(3.0, lambda: self.finish(transfer, "send", "declined"))
        else:
            self.later(3.0, lambda: self.move(transfer, "send", total, 0))

    # -- receiving ---------------------------------------------------------

    def do_set_visibility(self, command):
        self.visible += 1
        if command.get("visible"):
            turn = self.visible
            self.later(2.0, lambda: self.offer(turn))

    def offer(self, turn):
        if turn != self.visible or self.active:
            return
        self.incoming += 1
        transfer = f"in-{self.incoming}"
        self.active = transfer
        sender, kind, preview = "Zoë's Pixel 8", "files", None
        files = ["Holiday in Zürich.jpg", "Crème brûlée.mp4", LONG + ".pdf"]
        total, free = 48_300_000, 9_100_000_000
        if self.scenario == "text":
            kind, files, total, preview = "text", [], 412, "Hi, shall we meet at the café tomorrow at 9?"
        elif self.scenario == "link":
            kind, files, total = "link", [], 58
            preview = "https://example.com/photos/2026?album=naïve-café"
        elif self.scenario == "wifi_login":
            kind, files, total, preview = "wifi", [], 40, "Café Zoë 2.4"
        elif self.scenario == "no_space":
            total, free = 12_400_000_000, 310_000_000
        elif self.scenario == "many_files":
            files = [f"DCIM_{i:04}.jpg" for i in range(1, 1001)]
            total = 3_200_000_000
        elif self.scenario == "hostile_names":
            sender, files = HOSTILE_DEVICES[1][1] + "\u202e", HOSTILE_FILES
        self.offered = {"total": total, "files": files, "kind": kind, "preview": preview}
        self.emit(
            "request",
            transfer=transfer,
            kind=kind,
            pin=PIN,
            files=files,
            bytes=total,
            preview=preview,
            free_bytes=free,
            fits=total <= free,
            **{"from": sender},
        )
        if self.scenario == "sender_cancels":
            self.later(2.0, lambda: self.finish(transfer, "receive", "cancelled"))

    def do_accept(self, command):
        transfer = command["transfer"]
        if transfer != self.active:
            return
        if self.scenario == "no_space":
            self.emit("error", code="bad_command", message="The files do not fit")
            return
        self.later(0.6, lambda: self.move(transfer, "receive", self.offered["total"], 0))

    def do_decline(self, command):
        if command["transfer"] == self.active:
            self.finish(command["transfer"], "receive", "declined")

    # -- both directions ---------------------------------------------------

    def do_cancel(self, command):
        if command["transfer"] == self.active:
            transfer = self.active
            direction = "receive" if transfer.startswith("in-") else "send"
            self.later(1.5, lambda: self.finish(transfer, direction, "cancelled"))

    def if_active(self, transfer, action):
        if self.active == transfer:
            action()

    def move(self, transfer, direction, total, step):
        if self.active != transfer:
            return
        steps = int(TRANSFER_SECONDS * 8)
        done = total * step // steps
        reason, limit = FAILURES.get(self.scenario, (None, None))
        if reason and limit is not None and step >= limit * steps:
            self.finish(transfer, direction, "failed", reason)
            return
        if self.scenario == "crash" and step >= steps * 0.4:
            print("fake engine: crashing on purpose", file=sys.stderr, flush=True)
            os._exit(101)
        self.emit("progress", transfer=transfer, direction=direction, done=done, total=total)
        if step >= steps:
            self.finish(transfer, direction, "done")
            return
        self.later(TRANSFER_SECONDS / steps, lambda: self.move(transfer, direction, total, step + 1))

    def finish(self, transfer, direction, code, reason=None):
        if self.active == transfer:
            self.active = None
        elif code != "failed":
            return
        paths, text = [], None
        if code == "done" and direction == "receive":
            kind = self.offered["kind"]
            if kind == "files":
                names = [name.replace("/", "_") for name in self.offered["files"]]
                paths = [os.path.join(self.download_dir, name) for name in names]
            elif kind == "text":
                text = (
                    self.offered["preview"]
                    + "\n\n"
                    + "\n".join(
                        f"{i}. A received line of text with accents: café, naïve, Ångström." for i in range(1, 9)
                    )
                )
            elif kind == "link":
                text = self.offered["preview"]
            else:
                text = "test-password"
        self.emit(
            "result",
            transfer=transfer,
            direction=direction,
            code=code,
            reason=reason,
            message=f"fake result {reason or code}",
            paths=paths,
            text=text,
        )


def main():
    scenario = os.environ.get("FAKE_SCENARIO", "happy")
    if scenario not in SCENARIOS:
        sys.exit(f"unknown FAKE_SCENARIO {scenario!r}; use one of: {', '.join(SCENARIOS)}")
    FakeEngine(scenario, float(os.environ.get("FAKE_SPEED", "1"))).run()


if __name__ == "__main__":
    main()
