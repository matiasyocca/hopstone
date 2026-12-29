# Project definition

The name: a stone that skips from one side to the other.

## What it is

Hopstone sends files between an M5Stack Cardputer Zero and the device next to it,
using the sharing feature that device already has. Nothing gets installed on
the other side, and there is no account or server.

Today it speaks one protocol, Quick Share, so the other device is an Android
phone or tablet.

## Who it is for

Someone holding a Cardputer Zero who wants a file on or off it without a cable,
SSH or a cloud service. They use the built-in keyboard and a 320 x 170 screen.

## Scope

In scope:

- Send one or more files to a nearby device.
- Receive files, text, links and Wi-Fi logins, after accepting them.
- Work on a shared Wi-Fi network, or directly between the two devices.
- Run on Debian 13 on the Cardputer Zero, installed as one `.deb`.

Out of scope:

- An app for the phone, cloud storage, sync, or transfers over the internet.
- Running in the background. The device is visible only while Receive is open.
- Opening received links or files automatically.
- iPhones and other devices without Quick Share. See "Adding a protocol".

## Rules the product keeps

1. Nothing is saved until the person accepts it.
2. The device is hidden unless the person opens Receive.
3. The answer that changes nothing has focus first.
4. If a transfer will drop Wi-Fi, the screen says so before it starts.
5. Received files stay inside the download folder.
6. The identity and the interface are not tied to a protocol.

## Structure

| Part | Where | Job |
|---|---|---|
| Interface | `src/` (C++, LVGL) | Screens, keys, settings and wording. Knows nothing about radio. |
| Engine | `engine/` (Rust) | Finds devices and moves files. Runs as a child process of the interface. |
| Contract | `docs/PROTOCOL.md` | JSON messages, one per line, between the two. |
| Quick Share library | `third_party/rqs_lib/` | Pinned upstream copy plus `patches/`. |
| Packaging | `cmake/`, `packaging/`, `scripts/` | The arm64 `.deb` and its network permission rule. |
| Identity | `design/` | Logo, icon and design tokens. |

The interface is GPL-3.0 with parts from M5Stack's MIT template. The engine is
GPL-3.0, as the Quick Share library requires.

## Adding a protocol

Every message carries a `backend` field, and `"quickshare"` is the only value.
Both sides are built for that one value today: the interface ignores messages
from any other backend. A second protocol would need these changes:

1. The interface accepts more than one backend, and remembers which one each
   device and transfer belongs to.
2. A decision on whether one engine process speaks both protocols or each gets
   its own. Separate processes keep a crash in one from stopping the other.
3. `waiting` and `request` without a PIN, for protocols that have none. The
   screens already leave an empty PIN out.
4. The protocol's name in the row detail on "Send to". No new screens.

## State of the work

Version 0.1.0 has the interface, the engine, packaging and an on-device test
script. Transfers have not been tested on a real Cardputer Zero or with a real
phone; `scripts/device-test.py` is the test for that.

## The identity in the app

`design/logo/` holds the logo files and the rules for using them.
`design/tokens.json` is the source of every colour.

`src/view/ui_const.h` holds the same colours under these names:

| Constant | Token | Light | Dark |
|---|---|---|---|
| `kBody` | `ground` | `ffffff` | `180e15` |
| `kCard` | `raised` | `ffffff` | `21151d` |
| `kAction` | `bar` | `f6f1f4` | `120a10` |
| `kButton` | `button` | `f1eaee` | `2c1d27` |
| `kBorder` | `line` | `dccfd6` | `4a3843` |
| `kTextPrimary` | `ink` | `24101e` | `f6eef2` |
| `kTextMuted` | `ink-muted` | `6a5863` | `b9a7b1` |
| `kTextDisabled` | `ink-disabled` | `b5a8af` | `6f5f69` |
| `kSelection` | `light-on` | `ffc42e` | `ffc42e` |
| `kPrimary` | `accent` | `6b1f54` | `ffc42e` |
| `kSuccess` | `success` | `0b6b4a` | `6fd6a6` |
| `kWarning` | `warning` | `8f4e00` | `ffb067` |
| `kError` | `error` | `b3261e` | `ff9a8f` |
| `kOnSelection` | `on-light` | `24101e` | `24101e` |
| `kEdge` | `edge` | `8a7882` | `8f7b87` |
| `kBrand` | `brand` | `3a1230` | `4a1a3e` |
| `kOnBrand` | `on-brand` | `ffffff` | `ffffff` |

`kInfo` has no token. It only seeds LVGL's default theme, and equals `accent`.

The icons in `assets/images/` are copies of `design/logo/app-icon-80.png`,
`-100.png` and `-256.png`.

"Quick Share" still appears where it names the feature on the phone, such as "On
the phone, open Quick Share...". That is intended.

Test builds before 0.1.0 were named `vecino` and `quickshare-zero`. The package
replaces either one, and on first start the app copies their settings and engine
log (`src/app/earlier_names.cpp`).

`quickshare` in the engine's name, its variables and the `backend` field is the
protocol, not the app.
