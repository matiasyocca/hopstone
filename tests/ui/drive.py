#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Hopstone contributors
#
# SPDX-License-Identifier: GPL-3.0-only
"""Drives the real simulator with key presses against tools/fake_engine.py.

Needs Xvfb, xdotool and ffmpeg. For each scenario it checks the commands the UI
sent to the engine, that the UI and the engine both exit cleanly, and saves
320x170 screenshots for a person to look at.

    tests/ui/drive.py --app build/linux-x86-64/Debug/hopstone --out build/shots [scenario ...]
"""

import argparse
import concurrent.futures
import json
import os
import pathlib
import shutil
import signal
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
ENGINE = ROOT / "tools" / "fake_engine.py"
SCREEN = (155, 21, 320, 170)


class CheckFailed(Exception):
    pass


def make_home(home):
    """A home folder with the awkward cases: accents, long names, many files, hidden files."""
    photos = home / "Photos"
    photos.mkdir(parents=True)
    for index in range(1, 1001):
        (photos / f"IMG_{index:04}.jpg").write_bytes(b"x" * 2500)
    documents = home / "Course documents"
    documents.mkdir()
    (documents / "Café menu - crème brûlée.txt").write_text("hello")
    (documents / "Final_report_on_the_Ångström_expedition_corrected_and_approved_version_2026.pdf").write_bytes(
        b"x" * 1_400_000
    )
    (documents / "e\u0301clair recipe.txt").write_text("nfd")
    (home / "Résumés").mkdir()
    (home / "Unused").mkdir()
    (home / ".hidden-config").write_text("x")
    (home / "notes.txt").write_text("notes\n" * 200)
    (home / "test video.mp4").write_bytes(b"x" * 3_600_000)


class App:
    def __init__(self, options, display, scenario, engine=None, config=None, config_name="hopstone"):
        self.options = options
        self.display = display
        self.scenario = scenario
        self.directory = pathlib.Path(tempfile.mkdtemp(prefix="qs-ui-"))
        self.home = self.directory / "home"
        make_home(self.home)
        self.log = self.directory / "commands.jsonl"
        self.log.touch()
        self.environment = {
            **os.environ,
            "DISPLAY": display,
            "HOME": str(self.home),
            "XDG_STATE_HOME": str(self.directory / "state"),
            "XDG_CONFIG_HOME": str(self.directory / "config"),
            "QUICKSHARE_ENGINE": str(engine or ENGINE),
            "FAKE_SCENARIO": scenario,
            "FAKE_LOG": str(self.log),
            "SDL_VIDEODRIVER": "x11",
            "SDL_RENDER_DRIVER": "software",
            "LC_ALL": "C.UTF-8",
        }
        if config:
            path = self.directory / "config" / config_name
            path.mkdir(parents=True)
            (path / f"{config_name}.conf").write_text(config)
        self.output = open(self.directory / "app.log", "wb")
        self.process = subprocess.Popen(
            [str(options.app)], env=self.environment, stdout=self.output, stderr=subprocess.STDOUT
        )
        self.run("xdotool", "search", "--sync", "--name", "^Hopstone$")
        # Without a window manager the keys go to the window under the pointer.
        self.run("xdotool", "mousemove", "20", "300")
        time.sleep(1.5)

    def run(self, *command):
        subprocess.run(command, env=self.environment, check=True, stdout=subprocess.DEVNULL, timeout=20)

    def keys(self, *names, pause=0.12):
        for name in names:
            self.run("xdotool", "key", name)
            time.sleep(pause)

    def type(self, text):
        self.run("xdotool", "type", "--delay", "40", text)

    def shot(self, name):
        x, y, width, height = SCREEN
        target = self.options.out / f"{self.scenario}-{name}.png"
        time.sleep(0.25)
        self.run(
            "ffmpeg",
            "-v",
            "error",
            "-y",
            "-f",
            "x11grab",
            "-draw_mouse",
            "0",
            "-video_size",
            f"{width}x{height}",
            "-i",
            f"{self.display}+{x},{y}",
            "-frames:v",
            "1",
            str(target),
        )

    def commands(self, name=None):
        found = [json.loads(line) for line in self.log.read_text().splitlines()]
        return [item for item in found if name is None or item["cmd"] == name]

    def wait_command(self, command, /, count=1, seconds=8.0, **fields):
        def matching():
            return [
                item for item in self.commands(command) if all(item.get(key) == value for key, value in fields.items())
            ]

        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if len(matching()) >= count:
                return matching()[-1]
            time.sleep(0.05)
        raise CheckFailed(f"no {command} {fields} from the UI; got {self.commands()}")

    def check(self, condition, what):
        if not condition:
            raise CheckFailed(f"{what}; commands: {self.commands()}")

    def engine_pids(self):
        found = subprocess.run(["pgrep", "-P", str(self.process.pid)], capture_output=True, text=True, check=False)
        return [int(pid) for pid in found.stdout.split()]

    def close(self):
        engines = self.engine_pids()
        if self.process.poll() is not None:
            raise CheckFailed(f"the app exited early with {self.process.returncode}")
        self.process.send_signal(signal.SIGTERM)
        try:
            status = self.process.wait(timeout=8)
        except subprocess.TimeoutExpired as error:
            raise CheckFailed("the app did not exit after SIGTERM") from error
        self.check(status == 0, f"the app exited with {status}")
        time.sleep(0.1)
        for pid in engines:
            self.check(not pathlib.Path(f"/proc/{pid}").exists(), "the engine outlived the app")

    def abandon(self):
        if self.process.poll() is None:
            self.process.kill()
            self.process.wait()
        self.output.close()
        if not self.options.keep:
            shutil.rmtree(self.directory, ignore_errors=True)


# -- shared steps --------------------------------------------------------------


def choose_two_files(app):
    """From Home: send notes.txt and the video, which come last in the home folder."""
    app.keys("5")
    app.keys("End", "Return", "Up", "Return")


def go_to_devices(app):
    choose_two_files(app)
    app.keys("8")
    app.wait_command("discover", on=True)
    time.sleep(1.9)


def send_first_device(app):
    go_to_devices(app)
    app.keys("Return")
    return app.wait_command("send")


def open_request(app):
    app.keys("6")
    app.wait_command("set_visibility", visible=True)
    time.sleep(3.2)


def accept_request(app):
    open_request(app)
    app.keys("Right", "Return")
    app.wait_command("accept", transfer="in-1")


def check_send(app):
    sent = app.wait_command("send")
    names = sorted(os.path.basename(path) for path in sent["files"])
    app.check(names == ["notes.txt", "test video.mp4"], "wrong files sent")
    app.check(sent["device"] == "d1", "wrong device")
    app.wait_command("discover", on=False)
    order = [item["cmd"] for item in app.commands()]
    app.check(order.index("send") < len(order) - 1 - order[::-1].index("discover"), "discovery ended before send")


# -- scenarios -----------------------------------------------------------------


def happy(app):
    time.sleep(1.0)
    app.shot("01-home")
    app.keys("5")
    app.shot("02-files")
    app.keys("Return")
    app.shot("03-folder")
    app.keys("Down", "Down", "Return")
    app.shot("04-long-name")
    app.keys("7", "Escape")
    app.keys("5")
    app.shot("05-hidden")
    app.keys("5", "Escape")
    choose_two_files(app)
    app.shot("06-chosen")
    app.keys("8")
    app.wait_command("discover", on=True)
    app.shot("07-searching")
    time.sleep(1.9)
    app.shot("08-devices")
    app.keys("Return")
    check_send(app)
    app.shot("09-connecting")
    time.sleep(1.0)
    app.shot("10-waiting")
    time.sleep(4.5)
    app.shot("11-progress")
    time.sleep(4.0)
    app.shot("12-sent")
    app.check(not app.commands("cancel"), "nothing was cancelled")
    app.keys("Escape")
    # Receive. A stray Enter while the request pops up must not accept it.
    app.keys("6")
    app.wait_command("set_visibility", visible=True)
    app.shot("13-receive")
    time.sleep(2.7)
    app.shot("14-request")
    app.check(not app.commands("accept"), "accepted by itself")
    app.keys("Right")
    app.shot("15-accept-focus")
    app.keys("Return")
    app.wait_command("accept", transfer="in-1")
    time.sleep(3.5)
    app.shot("16-receiving")
    time.sleep(4.5)
    app.shot("17-saved")
    app.wait_command("set_visibility", visible=False)
    # Fn+H on the device.
    app.keys("Escape", "F1")
    app.shot("18-help")
    app.keys("Escape")


def stray_enter(app):
    open_request(app)
    app.keys("Return")
    app.wait_command("decline", transfer="in-1")
    app.check(not app.commands("accept"), "a stray Enter accepted")
    app.shot("declined")
    app.keys("Escape")
    app.wait_command("set_visibility", visible=False)
    app.keys("6")
    app.wait_command("set_visibility", visible=True, count=2)
    # Enter hammered while the request appears: the guard swallows the first ones, then it declines.
    for _ in range(30):
        app.keys("Return", pause=0.09)
    app.check(not app.commands("accept"), "hammering Enter accepted")


def declined(app):
    send_first_device(app)
    time.sleep(4.0)
    app.shot("result")
    app.keys("8")
    app.wait_command("discover", on=True, count=2)
    time.sleep(1.8)
    app.shot("retry")
    app.keys("Return")
    second = app.wait_command("send", count=2)
    app.check(second["transfer"] != app.commands("send")[0]["transfer"], "a transfer id was used twice")


def disconnect(app):
    send_first_device(app)
    time.sleep(5.0)
    app.shot("progress")
    time.sleep(2.5)
    app.shot("result")


def needs_wifi(app):
    go_to_devices(app)
    app.shot("devices")
    app.keys("Return")
    app.shot("warning")
    app.check(not app.commands("send"), "sent without the warning")
    app.keys("Return")
    time.sleep(0.3)
    app.check(not app.commands("send"), "Enter on the default button sent")
    app.keys("Return", "Right")
    app.shot("warning-send")
    app.keys("Return")
    app.wait_command("send")
    time.sleep(4.2)
    app.shot("result")


def bluetooth_device(app):
    app.keys("5", "End", "Up", "Return", "8")
    app.wait_command("discover", on=True)
    time.sleep(1.8)
    app.keys("Return")
    app.wait_command("send")  # A small file over Bluetooth needs no warning.


def no_space(app):
    open_request(app)
    app.shot("request")
    app.keys("Right", "8")
    time.sleep(0.3)
    app.check(not app.commands("accept"), "accepted although it does not fit")
    app.keys("Right", "Return")
    app.wait_command("decline", transfer="in-1")
    app.check(not app.commands("accept"), "accepted although it does not fit")
    app.keys("Escape")
    send_first_device(app)
    time.sleep(4.0)
    app.shot("send-result")


def text(app):
    open_request(app)
    app.shot("request")
    app.keys("8")
    app.wait_command("accept")
    time.sleep(9.5)
    app.shot("result")
    app.keys("Down", "Down", "Down")
    app.shot("scrolled")


def link(app):
    open_request(app)
    app.shot("request")
    app.keys("8")
    app.wait_command("accept")
    time.sleep(9.5)
    app.shot("result")


def wifi_login(app):
    open_request(app)
    app.shot("request")


def many_devices(app):
    go_to_devices(app)
    time.sleep(1.5)
    app.shot("top")
    time.sleep(3.0)  # Until the engine has reported d3 gone.
    app.keys(*["x"] * 12, pause=0.05)
    app.shot("middle")
    app.keys("Return")
    sent = app.wait_command("send")
    app.check(sent["device"] == "d14", f"wrong device {sent['device']}")


def many_files(app):
    # Photos holds 1000 files.
    app.keys("5", "Down", "Return", "6")
    app.shot("all-chosen")
    app.keys("8")
    time.sleep(2.2)
    app.shot("devices")
    app.keys("Return")
    sent = app.wait_command("send")
    app.check(len(sent["files"]) == 1000, f"{len(sent['files'])} files sent")
    time.sleep(4.5)
    app.shot("sending")
    time.sleep(6.0)
    app.shot("sent")
    app.keys("Escape")
    open_request(app)
    app.shot("request")
    app.keys("8")
    time.sleep(8.0)
    app.shot("saved")
    app.keys(*["Down"] * 6, pause=0.05)
    app.shot("saved-scrolled")


def hostile_names(app):
    go_to_devices(app)
    time.sleep(2.2)
    app.shot("devices")
    app.keys("Down", "Down")
    app.keys("Return")
    app.wait_command("send", device="h3")
    time.sleep(1.4)
    app.shot("waiting")
    time.sleep(8.6)
    app.shot("sent")
    app.keys("Escape")
    open_request(app)
    app.shot("request")
    app.keys("8")
    time.sleep(8.0)
    app.shot("saved")


def crash(app):
    before = app.engine_pids()
    send_first_device(app)
    time.sleep(8.0)
    app.shot("result")
    time.sleep(1.5)
    app.check(not app.engine_pids(), "the engine was restarted without being asked")
    app.keys("8")
    app.wait_command("discover", on=True, count=2)
    app.check(app.engine_pids() and app.engine_pids() != before, "no new engine")
    time.sleep(1.9)
    app.shot("restarted")


def silent(app):
    app.shot("starting")
    app.keys("6")
    app.shot("receive")
    time.sleep(21)
    app.shot("timeout")
    app.check(not app.engine_pids(), "a silent engine was left running")
    app.keys("Escape")
    app.shot("home")


def bluetooth_off(app):
    app.shot("home")
    time.sleep(3)
    app.shot("home-later")
    go_to_devices(app)
    app.shot("devices")
    app.keys("Escape", "Escape", "6")
    app.shot("receive")


def no_lan(app):
    app.shot("home")
    go_to_devices(app)
    app.keys("Return")
    app.shot("warning")
    app.check(not app.commands("send"), "sent without the warning")
    app.keys("8")
    app.wait_command("send")
    time.sleep(1.5)
    app.keys("Escape")
    app.shot("cancelling")
    app.wait_command("cancel")
    time.sleep(2.0)
    app.shot("cancelled")
    app.keys("Escape")
    open_request(app)
    app.shot("request")


def cancel_running(app):
    send_first_device(app)
    time.sleep(5.0)
    app.keys("Escape")
    app.shot("armed")
    app.check(not app.commands("cancel"), "one key press stopped a running transfer")
    app.keys("Escape")
    app.wait_command("cancel")
    app.shot("cancelling")
    time.sleep(2.0)
    app.shot("result")


def sender_cancels(app):
    open_request(app)
    time.sleep(2.0)
    app.shot("result")
    app.check(not app.commands("accept") and not app.commands("decline"), "answered a cancelled request")


def failure(app):
    send_first_device(app)
    time.sleep(6.0)
    app.shot("result")


def startup_error(app):
    app.shot("home")
    app.keys("6")
    app.shot("receive")
    app.keys("8")
    time.sleep(1.5)
    app.shot("again")


def missing_engine(app):
    app.shot("home")
    app.keys("5", "End", "Return", "8")
    app.shot("devices")
    app.keys("8")
    app.shot("still-missing")


def settings(app):
    app.keys("7")
    app.shot("list")
    app.keys("Return")
    app.shot("name")
    app.keys(*["BackSpace"] * 32, pause=0.03)
    app.keys("Return")
    app.shot("empty-name")
    app.type("Zero 45678 fxzc")
    app.shot("typed")
    app.keys("Return")
    app.wait_command("configure", name="Zero 45678 fxzc")
    app.keys("Down", "Return")
    app.shot("folder")
    app.keys("Down", "Down", "Return", "8")
    app.wait_command("configure", download_dir=str(app.home / "Résumés"))
    app.shot("saved")
    app.keys("Down", "Return")
    app.shot("dark")
    saved = (app.directory / "config" / "hopstone" / "hopstone.conf").read_text()
    for line in ("device_name=Zero 45678 fxzc", f"download_dir={app.home / 'Résumés'}", "dark_mode=yes"):
        app.check(line in saved.splitlines(), f"{line} is not in the config")


def dark(app):
    app.wait_command("configure", name="Zoë's Cardputer")
    app.shot("home")
    choose_two_files(app)
    app.shot("files")
    app.keys("8")
    time.sleep(2.2)
    app.shot("devices")
    app.keys("Return")
    time.sleep(6.0)
    app.shot("sending")
    time.sleep(4.5)
    app.keys("Escape")
    open_request(app)
    app.shot("request")


def earlier_settings(app):
    app.wait_command("configure", name="Zoë's Cardputer")
    app.shot("home")
    earlier = app.directory / "config" / "vecino" / "vecino.conf"
    copied = app.directory / "config" / "hopstone" / "hopstone.conf"
    app.check(copied.read_bytes() == earlier.read_bytes(), "the earlier settings were not copied as they were")


def hold_to_exit(app):
    app.run("xdotool", "keydown", "Escape")
    time.sleep(0.3)
    app.shot("hint")
    time.sleep(0.8)
    app.run("xdotool", "keyup", "Escape")
    try:
        status = app.process.wait(timeout=8)
    except subprocess.TimeoutExpired as error:
        raise CheckFailed("holding ESC did not close the app") from error
    app.check(status == 0, f"the app exited with {status}")


DARK_CONFIG = "[application]\ndark_mode=yes\n\n[sharing]\ndevice_name=Zoë's Cardputer\n"

# name: (function, FAKE_SCENARIO, extra App arguments)
RUNS = {
    **{
        run.__name__: (run, run.__name__, {})
        for run in (
            happy,
            declined,
            disconnect,
            needs_wifi,
            no_space,
            text,
            link,
            many_devices,
            hostile_names,
            crash,
            silent,
            bluetooth_off,
            no_lan,
            bluetooth_device,
            many_files,
            sender_cancels,
            startup_error,
            wifi_login,
        )
    },
    "busy": (failure, "busy", {}),
    "not_found": (failure, "not_found", {}),
    "internal": (failure, "internal", {}),
    "stray_enter": (stray_enter, "happy", {}),
    "cancel_running": (cancel_running, "happy", {}),
    "settings": (settings, "happy", {}),
    "hold_to_exit": (hold_to_exit, "happy", {}),
    "missing_engine": (missing_engine, "happy", {"engine": "/nonexistent/quickshare-engine"}),
    "dark": (dark, "happy", {"config": DARK_CONFIG}),
    "earlier_settings": (earlier_settings, "happy", {"config": DARK_CONFIG, "config_name": "vecino"}),
}


def run_one(options, index, name):
    """Runs one scenario on its own display. Returns a report line and whether it passed."""
    run, scenario, arguments = RUNS[name]
    display = f":{options.first_display + index}"
    server = subprocess.Popen(
        ["Xvfb", display, "-screen", "0", "630x405x24", "-nolisten", "tcp"],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    time.sleep(1.0)
    app = None
    try:
        app = App(options, display, scenario, **arguments)
        app.scenario = name
        run(app)
        if name != "hold_to_exit":
            app.close()
        return f"PASS {name}", True
    except (CheckFailed, subprocess.SubprocessError) as error:
        log = (app.directory / "app.log").read_text(errors="replace")[-1500:] if app else ""
        return f"FAIL {name}: {error}\n{log}", False
    finally:
        if app:
            app.abandon()
        server.terminate()
        server.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--app", type=pathlib.Path, default=ROOT / "build/linux-x86-64/Debug/hopstone")
    parser.add_argument("--out", type=pathlib.Path, default=ROOT / "build/ui-shots")
    parser.add_argument("--first-display", type=int, default=70)
    parser.add_argument("--jobs", type=int, default=2, help="scenarios to run at once")
    parser.add_argument("--keep", action="store_true", help="keep the temporary home folders and logs")
    parser.add_argument("scenarios", nargs="*", metavar="scenario", help=", ".join(RUNS))
    options = parser.parse_args()
    unknown = set(options.scenarios) - set(RUNS)
    if unknown:
        parser.error(f"unknown scenario: {', '.join(sorted(unknown))}")
    options.out.mkdir(parents=True, exist_ok=True)

    names = options.scenarios or list(RUNS)
    passed = True
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        jobs = [pool.submit(run_one, options, index, name) for index, name in enumerate(names)]
        for job in concurrent.futures.as_completed(jobs):
            report, good = job.result()
            print(report, flush=True)
            passed = passed and good
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
