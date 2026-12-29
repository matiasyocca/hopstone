#!/usr/bin/env python3
"""Two engines on two network namespaces, sending to each other for real.

Covers discovery (mDNS), the encrypted handshake, consent and file contents
over a shared network. It can't cover Bluetooth or Wi-Fi hotspots.

    cargo build && sudo python3 tests/e2e.py [path/to/engine]
"""
import hashlib
import json
import os
import queue
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
BIN = sys.argv[1] if len(sys.argv) > 1 else str(HERE.parent / "target/debug/quickshare-engine")
SENDER = os.environ.get("E2E_SENDER", BIN)


def sh(cmd, check=True):
    subprocess.run(cmd, shell=True, check=check, stderr=None if check else subprocess.DEVNULL)


class Engine:
    def __init__(self, ns, name, root, binary=BIN, env=None):
        self.dir = Path(root) / name / "in"
        self.log = open(Path(root) / f"{name}.log", "w")
        self.p = subprocess.Popen(
            ["ip", "netns", "exec", ns, binary, "--name", name, "--download-dir", str(self.dir)],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.log, text=True,
            env={**os.environ, **(env or {})})
        self.q = queue.Queue()
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.p.stdout:
            self.q.put(json.loads(line))

    def cmd(self, cmd, **fields):
        self.p.stdin.write(json.dumps({"backend": "quickshare", "cmd": cmd, **fields}) + "\n")
        self.p.stdin.flush()

    def wait(self, event, timeout=30, **match):
        end = time.time() + timeout
        seen = []
        while time.time() < end:
            try:
                e = self.q.get(timeout=max(0.01, end - time.time()))
            except queue.Empty:
                break
            seen.append(e)
            if e["event"] == event and all(e.get(k) == v for k, v in match.items()):
                return e
        raise AssertionError(f"no {event} {match}; saw {seen[-5:]}")


def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def find(a, name):
    a.cmd("discover", on=True)
    return a.wait("device", name=name)["id"]


def offer(a, b, n, files):
    """Starts a send from a to b and returns b's request."""
    device = find(a, "Bob")
    a.cmd("discover", on=False)
    a.cmd("send", transfer=n, device=device, files=[str(f) for f in files])
    waiting = a.wait("waiting", transfer=n)
    request = b.wait("request")
    assert waiting["pin"] == request["pin"] != "", (waiting, request)
    return request


def main():
    root = tempfile.mkdtemp(prefix="qs-e2e-")
    sh("ip netns del qsa; ip netns del qsb", check=False)
    sh("ip netns add qsa && ip netns add qsb && ip link add qsa0 netns qsa type veth peer name qsb0 netns qsb")
    for ns, ip in (("qsa", "10.77.0.1"), ("qsb", "10.77.0.2")):
        sh(f"ip -n {ns} addr add {ip}/24 dev {ns}0 && ip -n {ns} link set {ns}0 up && ip -n {ns} link set lo up")
    time.sleep(1)
    files = Path(root) / "files"
    files.mkdir()
    for name, size in (("small.txt", 1000), ("crème brûlée.jpg", 5_000_000), ("big.bin", 100_000_000)):
        (files / name).write_bytes(os.urandom(size))
    a = Engine("qsa", "Alice", root, SENDER)
    b = Engine("qsb", "Bob", root)
    passed = 0

    def ok(what):
        nonlocal passed
        passed += 1
        print(f"PASS {what}", flush=True)

    try:
        assert a.wait("ready")["protocol"] == 1
        b.wait("ready")
        b.cmd("set_visibility", visible=True)

        for i, group in enumerate((["small.txt"], ["crème brûlée.jpg"], ["big.bin"], ["small.txt", "crème brûlée.jpg"])):
            r = offer(a, b, f"t{i}", [files / f for f in group])
            assert sorted(r["files"]) == sorted(group) and r["from"] == "Alice" and r["fits"], r
            assert not any(b.dir.glob(group[0])) or i == 3, "saved before consent"
            start = time.time()
            b.cmd("accept", transfer=r["transfer"])
            got = b.wait("result", timeout=120)
            assert got["code"] == "done", got
            assert a.wait("result", timeout=60, transfer=f"t{i}")["code"] == "done"
            assert sorted(map(sha, got["paths"])) == sorted(sha(files / f) for f in group), got
            ok(f"send {group} ({time.time() - start:.1f} s)")
        assert (b.dir / "small (1).txt").exists() and sha(b.dir / "small.txt") == sha(files / "small.txt")
        ok("a repeated name doesn't overwrite")

        r = offer(a, b, "no", [files / "small.txt"])
        before = sorted(b.dir.iterdir())
        b.cmd("decline", transfer=r["transfer"])
        assert a.wait("result", transfer="no")["code"] == "declined"
        assert b.wait("result")["code"] == "declined" and sorted(b.dir.iterdir()) == before
        ok("decline")

        for who in ("sender", "receiver"):
            r = offer(a, b, who, [files / "big.bin"])
            before = sorted(b.dir.iterdir())
            b.cmd("accept", transfer=r["transfer"])
            b.wait("progress")
            if who == "sender":
                a.cmd("cancel", transfer=who)
            else:
                b.cmd("cancel", transfer=r["transfer"])
            ra, rb = a.wait("result", transfer=who), b.wait("result")
            assert ra["code"] in ("cancelled", "failed") and rb["code"] in ("cancelled", "failed"), (ra, rb)
            time.sleep(1)
            assert sorted(b.dir.iterdir()) == before, "partial file left behind"
            ok(f"cancel by {who} (sender: {ra['code']}, receiver: {rb['code']})")

        a.cmd("send", transfer="x", device="nobody", files=[str(files / "small.txt")])
        assert a.wait("result", transfer="x")["reason"] == "not_found"
        a.p.stdin.write("garbage\n")
        a.p.stdin.flush()
        assert a.wait("error")["code"] == "bad_command"
        ok("bad input is reported, not fatal")

        r = offer(a, b, "die", [files / "big.bin"])
        before = sorted(b.dir.iterdir())
        b.cmd("accept", transfer=r["transfer"])
        b.wait("progress")
        a.p.kill()
        rb = b.wait("result", timeout=60)
        assert (rb["code"], rb["reason"]) == ("failed", "disconnected"), rb
        assert sorted(b.dir.iterdir()) == before
        ok("sender dies mid-transfer")

        b.p.stdin.close()
        assert b.p.wait(timeout=15) == 0
        ok("engine exits when the UI goes away")
        print(f"{passed} passed")
    except Exception:
        print(f"logs in {root}", file=sys.stderr)
        raise
    finally:
        for e in (a, b):
            if e.p.poll() is None:
                e.p.kill()
        sh("ip netns del qsa; ip netns del qsb", check=False)


if __name__ == "__main__":
    main()
