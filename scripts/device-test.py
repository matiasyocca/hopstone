#!/usr/bin/env python3
"""Tests Quick Share between this Cardputer Zero and one Android phone.

    python3 device-test.py --phone "Pixel 9"                 same Wi-Fi
    python3 device-test.py --phone "Pixel 9" --no-network    phone off your Wi-Fi

For each file: it sends the file to the phone, then waits for you to share that
same file back, and compares the two. Results go to ~/quickshare-test/.

With --no-network this device leaves its Wi-Fi during large transfers, which
drops SSH. The test ignores that and keeps going; read the report afterwards.

Only transfers from the phone you name are accepted, and only while this runs.
"""
import argparse
import hashlib
import json
import os
import platform
import queue
import re
import signal
import subprocess
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
SIZES = {"100KB": 100_000, "5MB": 5_000_000, "100MB": 100_000_000}
# What the library decided about radios; the useful part of its log.
INTERESTING = re.compile(r"BWU|Join:|Hotspot|[Bb]ands|L2cap|RFCOMM|dial|ERROR|WARN")


def run(*cmd):
    try:
        return subprocess.run(cmd, capture_output=True, text=True, timeout=10).stdout.strip()
    except (OSError, subprocess.TimeoutExpired):
        return ""


class Report:
    def __init__(self, path):
        self.file = open(path, "w", buffering=1)

    def __call__(self, line=""):
        self.file.write(line + "\n")
        try:
            print(line, flush=True)
        except OSError:
            pass  # SSH is gone; the file still has it


class Engine:
    def __init__(self, binary, name, folder, log):
        self.log_path = log
        self.p = subprocess.Popen(
            [binary, "--name", name, "--download-dir", str(folder)],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=open(log, "w"), text=True,
            env={**os.environ, "RUST_LOG": "info,rqs_lib=debug,mdns_sd=off,bluez_async=error,btleplug=error"},
            start_new_session=True)
        self.q = queue.Queue()
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.p.stdout:
            self.q.put(json.loads(line))
        self.q.put(None)

    def cmd(self, cmd, **fields):
        self.p.stdin.write(json.dumps({"backend": "quickshare", "cmd": cmd, **fields}) + "\n")
        self.p.stdin.flush()

    def events(self, timeout):
        end = time.time() + timeout
        while (left := end - time.time()) > 0:
            try:
                e = self.q.get(timeout=left)
            except queue.Empty:
                return
            if e is None:
                raise RuntimeError(f"the engine stopped; see {self.log_path}")
            yield e

    def memory_mb(self):
        try:
            m = re.search(r"VmHWM:\s+(\d+)", Path(f"/proc/{self.p.pid}/status").read_text())
            return int(m[1]) / 1024
        except (OSError, TypeError):
            return 0


def sha(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while block := f.read(1 << 20):
            h.update(block)
    return h.hexdigest()


def is_phone(name, wanted):
    return wanted.casefold() in name.casefold()


def follow(engine, say, transfer, timeout, prompt="accept it on the phone"):
    """Returns (result, seconds of actual transfer)."""
    start = last = None
    for e in engine.events(timeout):
        if e.get("transfer") != transfer:
            continue
        if e["event"] == "waiting":
            say(f"    {prompt}; PIN {e['pin']}")
        elif e["event"] == "progress":
            start = start or time.time()
            if not last or time.time() - last > 5:
                last = time.time()
                say(f"    {100 * e['done'] // max(1, e['total'])}%")
        elif e["event"] == "result":
            return e, time.time() - (start or time.time())
    engine.cmd("cancel", transfer=transfer)
    return {"code": "failed", "reason": "test timeout", "message": ""}, 0


def outcome(result, size, seconds):
    if result["code"] == "done":
        return f"PASS {size / max(seconds, 0.05) / 1e6:.2f} MB/s, {seconds:.1f} s"
    return f"FAIL {result['code']} ({result['reason'] or result['message']})"


def find(engine, say, phone, via):
    engine.cmd("discover", on=True)
    device = None
    for e in engine.events(90):
        if e["event"] == "device" and is_phone(e["name"], phone):
            device = e
            if via == e["via"]:
                break
    engine.cmd("discover", on=False)
    if device:
        say(f"    found {device['name']} over {device['via']}")
    return device


def send(engine, say, phone, label, path, via, timeout):
    say(f"\n[{label}] sending to the phone. Open Quick Share > Receive on it.")
    device = find(engine, say, phone, via)
    if not device:
        return "FAIL phone not found", ""
    engine.cmd("send", transfer=f"send-{label}", device=device["id"], files=[str(path)])
    result, seconds = follow(engine, say, f"send-{label}", timeout)
    return outcome(result, path.stat().st_size, seconds), device["via"]


def expect(result, code):
    return "PASS" if result["code"] == code else f"FAIL {result['code']}, expected {code}"


def phone_declines(engine, say, phone, path, via):
    say("\n[decline] sending again. This time tap DECLINE on the phone.")
    device = find(engine, say, phone, via)
    if not device:
        return "FAIL phone not found"
    engine.cmd("send", transfer="declined", device=device["id"], files=[str(path)])
    return expect(follow(engine, say, "declined", 90, "DECLINE it on the phone")[0], "declined")


def cancel_midway(engine, say, phone, path, via):
    say(f"\n[cancel] sending {path.name}. Accept it; this device cancels once it starts.")
    device = find(engine, say, phone, via)
    if not device:
        return "FAIL phone not found"
    engine.cmd("send", transfer="cancelled", device=device["id"], files=[str(path)])
    for e in engine.events(180):
        if e.get("transfer") != "cancelled":
            continue
        if e["event"] == "waiting":
            say(f"    accept it on the phone; PIN {e['pin']}")
        elif e["event"] == "progress":
            engine.cmd("cancel", transfer="cancelled")
        elif e["event"] == "result":
            return expect(e, "cancelled")
    return "FAIL it never started"


def we_decline(engine, say, phone, received):
    say("\n[decline here] share any file from the phone to this device. It will be declined.")
    before = sorted(received.iterdir())
    engine.cmd("set_visibility", visible=True)
    try:
        for e in engine.events(180):
            if e["event"] == "request" and is_phone(e["from"], phone):
                engine.cmd("decline", transfer=e["transfer"])
                result, _ = follow(engine, say, e["transfer"], 30)
                if sorted(received.iterdir()) != before:
                    return "FAIL a declined file was saved"
                return expect(result, "declined")
        return "FAIL nothing arrived within 3 minutes"
    finally:
        engine.cmd("set_visibility", visible=False)


def receive(engine, say, phone, label, path, timeout):
    say(f"\n[{label}] now share {path.name} back from the phone to this device.")
    engine.cmd("set_visibility", visible=True)
    try:
        for e in engine.events(180):
            if e["event"] != "request":
                continue
            if not is_phone(e["from"], phone) or not e["fits"]:
                say(f"    declined a request from {e['from']}")
                engine.cmd("decline", transfer=e["transfer"])
                continue
            say(f"    accepting from {e['from']}; PIN {e['pin']}")
            engine.cmd("accept", transfer=e["transfer"])
            result, seconds = follow(engine, say, e["transfer"], timeout)
            text = outcome(result, path.stat().st_size, seconds)
            if result["code"] == "done" and sha(path) not in map(sha, result["paths"]):
                return "FAIL the file differs from the one we sent"
            return text
        return "FAIL nothing arrived within 3 minutes"
    finally:
        engine.cmd("set_visibility", visible=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--phone", required=True, help="part of the phone's Quick Share name")
    parser.add_argument("--no-network", action="store_true", help="the phone is not on this device's Wi-Fi")
    parser.add_argument("--sizes", default="100KB,5MB,100MB")
    parser.add_argument("--transfers-only", action="store_true", help="skip the decline and cancel checks")
    parser.add_argument("--engine", default=str(HERE / "quickshare-engine"))
    parser.add_argument("--out", default=str(Path.home() / "quickshare-test"))
    args = parser.parse_args()
    signal.signal(signal.SIGHUP, signal.SIG_IGN)

    mode = "no-network" if args.no_network else "same-wifi"
    tag = f"{time.strftime('%Y%m%d-%H%M%S')}-{mode}-{Path(args.engine).name}"
    out = Path(args.out)
    received = out / f"received-{tag}"
    received.mkdir(parents=True)
    report_path, log_path = out / f"report-{tag}.md", out / f"engine-{tag}.log"
    say = Report(report_path)

    say(f"# Quick Share device test: {mode}\n")
    model = Path("/proc/device-tree/model")
    say(f"- Device: {model.read_text().strip(chr(0)) if model.exists() else platform.machine()}")
    say(f"- Kernel: {platform.release()}")
    say(f"- OS: {re.sub('.*PRETTY_NAME=.([^\"]*).*', chr(92) + '1', Path('/etc/os-release').read_text(), flags=re.S)}")
    say(f"- NetworkManager: {run('nmcli', '--version') or 'not found'}")
    bands = re.findall(r"WIFI-PROPERTIES\.(\w+GHZ):(\w+)", run("nmcli", "-t", "-f", "WIFI-PROPERTIES", "device", "show"))
    say(f"- Wi-Fi bands: {', '.join(f'{b} {v}' for b, v in bands) or 'unknown'}")
    allowed = dict(re.findall(r"NetworkManager\.(\S+?):(\w+)", run("nmcli", "-t", "-f", "PERMISSION,VALUE", "general", "permissions")))
    blocked = [p for p in ("network-control", "settings.modify.system", "wifi.share.protected") if allowed.get(p) != "yes"]
    say(f"- Wi-Fi permissions: {'missing ' + ', '.join(blocked) if blocked else 'ok'}")
    say(f"- Phone: {args.phone}")
    say(f"- Engine: {args.engine}")
    say(f"- Log: {log_path}")

    if args.no_network and blocked:
        say("\nThis user can't create Wi-Fi connections. Install 49-hopstone.rules first (see README).")
        return 1

    engine = Engine(args.engine, "Cardputer test", received, log_path)
    rows = []
    try:
        for e in engine.events(30):
            if e["event"] == "network":
                say(f"- Wi-Fi: {e['wifi']}; Bluetooth on: {e['bluetooth']}")
                if args.no_network and not e["bluetooth"]:
                    say("\nBluetooth is off, and --no-network needs it.")
                    return 1
                break
        via_wanted = "bluetooth" if args.no_network else "wifi"
        paths = []
        for label in args.sizes.split(","):
            path = out / f"qs-{label}.bin"
            if not path.exists():
                with open(path, "wb") as f:
                    for left in range(SIZES[label], 0, -1_000_000):
                        f.write(os.urandom(min(left, 1_000_000)))
            paths.append(path)
            timeout = 120 + SIZES[label] / 100_000
            sent, via = send(engine, say, args.phone, label, path, via_wanted, timeout)
            say(f"    {sent}")
            rows.append((f"send {label}", sent, via))
            got = receive(engine, say, args.phone, label, path, timeout)
            say(f"    {got}")
            rows.append((f"receive {label}", got, ""))
        if not args.transfers_only:
            rows.append(("phone declines", phone_declines(engine, say, args.phone, paths[0], via_wanted), ""))
            say(f"    {rows[-1][1]}")
            rows.append(("cancel midway", cancel_midway(engine, say, args.phone, paths[-1], via_wanted), ""))
            say(f"    {rows[-1][1]}")
            rows.append(("we decline", we_decline(engine, say, args.phone, received), ""))
            say(f"    {rows[-1][1]}")
    except (RuntimeError, BrokenPipeError) as e:
        say(f"\nStopped: {e}")
        rows.append(("engine", "FAIL it stopped", ""))
    finally:
        memory = engine.memory_mb()
        try:
            engine.cmd("quit")
            engine.p.wait(timeout=20)
        except (OSError, ValueError, subprocess.TimeoutExpired):
            engine.p.kill()

    say("\n## Results\n\n| Test | Result | Found over |\n|---|---|---|")
    for row in rows:
        say("| " + " | ".join(row) + " |")
    say(f"\nPeak engine memory: {memory:.0f} MB")
    if args.no_network:
        for _ in range(30):
            if back := run("nmcli", "-t", "-f", "TYPE,STATE", "device"):
                if "wifi:connected" in back:
                    break
            time.sleep(1)
        say(f"Wi-Fi back afterwards: {'yes' if 'wifi:connected' in back else 'NO'}")
    say("\n## Radio decisions\n\n```")
    with open(log_path, errors="replace") as f:
        for line in [l.rstrip()[:300] for l in f if INTERESTING.search(l)][-200:]:
            # Keep hotspot names, never passwords, out of a report people share.
            say(re.sub(r'(password|psk)\W+\S+', r"\1 [hidden]", line, flags=re.I))
    say("```")
    say(f"\nReport: {report_path}")
    return 0 if rows and all(r[1].startswith("PASS") for r in rows) else 1


if __name__ == "__main__":
    sys.exit(main())
