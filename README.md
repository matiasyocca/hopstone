# Hopstone

Send files to and receive files from nearby Android phones with their built-in
Quick Share, from an M5Stack Cardputer Zero. The phone needs no extra app, and
there is no account or server.

![The home screen](screenshots/home.png)
![An incoming transfer](screenshots/request.png)

## Current limits

This is version 0.1.0, an early release.

- **Transfers have not been tested on a real Cardputer Zero or with a real
  phone.** The interface is tested in a desktop simulator against a scripted
  engine, and the engine has its own tests.
- It works on a shared Wi-Fi network. It is meant to work without one too, over
  a direct Wi-Fi link that takes the device off its network during the transfer.
- iPhones can't see it.
- The device is visible to phones only while the Receive screen is open.

## Install

Needs Debian 13 on the device, and a user in the `netdev` group. Build the
package as shown below, copy it to the device, and run:

```sh
sudo apt install ./hopstone_0.1.0_rev1_arm64.deb
```

The package adds a polkit rule (`packaging/49-hopstone.rules`) that lets
the `netdev` group change Wi-Fi connections from any session. Without it,
transfers without a shared network fail, because the app isn't started from a
login session.

On the phone, set Quick Share to receive from **Everyone**.

Received files go to `Downloads/Hopstone`, unless you choose another folder in
Settings.

## Build and test

On Debian 13:

```sh
sudo apt install build-essential cmake ninja-build git curl pkg-config python3 python3-venv \
    libpng-dev libjpeg-dev libfmt-dev libsdl2-dev libfreetype-dev zlib1g-dev \
    libdbus-1-dev protobuf-compiler
```

The UI needs CMake 3.31 or newer, and the engine needs [Rust](https://rustup.rs).

```sh
# UI in the desktop simulator, with a scripted engine
cmake --preset linux-x86-64 && cmake --build --preset linux-x86-64-dbg
QUICKSHARE_ENGINE=tools/fake_engine.py build/linux-x86-64/Debug/hopstone
ctest --preset linux-x86-64-dbg
tests/ui/drive.py                      # needs xvfb, xdotool and ffmpeg

# Engine
cd engine
cargo test
cargo build && sudo python3 tests/e2e.py   # two engines on two virtual networks
```

The arm64 package also needs a cross compiler (`crossbuild-essential-arm64`,
except on an arm64 machine) and zig, which can live in a virtual environment:

```sh
python3 -m venv ~/zig && ~/zig/bin/pip install ziglang==0.17.1 cargo-zigbuild==0.25.1
PATH="$HOME/zig/bin:$PATH" scripts/package-arm64.sh    # writes to dist/
```

The first builds download LVGL and nlohmann/json, and the package build also
downloads the Cardputer Zero SDK from its GitHub release.

## Test it on the device

`scripts/device-test.py` sends files to a phone, asks you to share them back,
and compares them. It writes a report to `~/quickshare-test/`.

```sh
python3 device-test.py --phone "Pixel 9"                # both on the same Wi-Fi
python3 device-test.py --phone "Pixel 9" --no-network   # phone off that Wi-Fi
```

The second one takes the device off Wi-Fi during large transfers, which drops
SSH. The test keeps running.

## Layout

- `src/`: the on-device UI (C++, LVGL), based on
  [CardputerZero/Template](https://github.com/CardputerZero/Template)
- `engine/`: the transfer engine (Rust), a child process of the UI
- `third_party/rqs_lib/`: the library from
  [open-quickshare](https://github.com/ignotusbucius/open-quickshare), rebuilt
  by `scripts/vendor-rqs-lib.sh` from a pinned commit and `patches/`
- [`docs/PROJECT.md`](docs/PROJECT.md): what the project is, its scope and rules
- [`docs/PROTOCOL.md`](docs/PROTOCOL.md): the messages between UI and engine
- `design/`: the logo, icon and design tokens

## Licence

[GPL-3.0](LICENSE), as the Quick Share library requires. Some parts keep their
own licences:

- Files from M5Stack's template, including the device pictures the simulator
  shows: [MIT](LICENSES/Template-MIT.txt)
- Fonts and icons: [Noto Sans under the OFL, Phosphor under MIT](assets/fonts/LICENSE.txt)
- Protocol definitions in `third_party/rqs_lib/src/proto_src/`:
  [Apache 2.0](LICENSES/Apache-2.0.txt) from Google, and
  [BSD](LICENSES/Chromium-BSD.txt) for `wire_format.proto` from Chromium

Hopstone is an independent project, not made or endorsed by Google or M5Stack.
Quick Share and Android are trademarks of Google LLC.
