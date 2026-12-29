# Engine protocol, version 1

The UI starts a transfer engine as a child process and talks to it over
stdin/stdout. Each message is one UTF-8 JSON object on one line. The engine's
stderr is a human-readable log and is never parsed.

The engine exits when its stdin closes, so it cannot outlive the UI.

The engine accepts `--name NAME` and `--download-dir DIR`. Without a non-empty
name, it uses the machine's hostname, or `Cardputer` if the hostname is empty or
unavailable. Device names are limited to 32 UTF-8 bytes. The UI applies a saved
device name with `configure` after the engine is ready.

Every message carries `"backend"`. This version has one backend,
`"quickshare"`. Receivers must ignore unknown events, commands and fields.

A `transfer` id is an opaque string, unique for the life of the engine
process. The UI chooses the id of a transfer it starts with `send`; the engine
chooses the id of an incoming one.

## Engine to UI

| `event` | Fields | Meaning |
|---|---|---|
| `ready` | `protocol` (1), `name`, `download_dir` | Startup finished. Always the first event. Also sent after `configure`. |
| `network` | `wifi` (SSID or null), `lan` (bool), `bluetooth` (bool) | Connection state. Sent after `ready` and whenever it changes. |
| `device` | `id`, `name`, `kind` (`phone`, `tablet`, `laptop`, `unknown`), `via` (`wifi`, `bluetooth`) | A receiver was found or changed. A foldable is a `phone`. |
| `gone` | `id` | A receiver left. |
| `waiting` | `transfer`, `pin` | The phone is asking its owner to accept our files. Show the PIN. |
| `request` | `transfer`, `from`, `kind` (`files`, `text`, `link`, `wifi`), `pin`, `files` (array of names), `bytes`, `preview` (string or null), `free_bytes`, `fits` (bool) | Someone wants to send to us. Nothing is saved until `accept`. If `fits` is false, `accept` is refused. |
| `progress` | `transfer`, `direction` (`send`, `receive`), `done`, `total` | Byte counts, at most ten times a second. |
| `result` | `transfer`, `direction`, `code`, `reason`, `message`, `paths` (array), `text` (string or null) | The transfer ended. Always the last event for that id. |
| `error` | `code`, `message` | A problem that belongs to no transfer. |

`result.code` is `done`, `declined`, `cancelled` or `failed`. `reason` is null
unless the code is `failed`:

| `reason` | Meaning |
|---|---|
| `disconnected` | The link dropped or could not be opened. |
| `needs_wifi` | Too large for Bluetooth, and no Wi-Fi link could be made. |
| `no_space` | The files do not fit in the download folder. |
| `not_found` | The device is no longer nearby, or a file to send is missing. |
| `busy` | Another transfer is running. |

`paths` holds the saved files of a finished receive. `text` holds received
text, a link or a Wi-Fi password. Neither is ever opened automatically.

`error.code` is `bad_command`, `bluetooth_off`, `startup` or `internal`.
After `startup` the engine exits.

## UI to engine

| `cmd` | Fields | Effect |
|---|---|---|
| `discover` | `on` (bool) | Start or stop looking for receivers. Devices already found can still be sent to after stopping. Starting again forgets them and reports every device afresh. |
| `send` | `transfer`, `device`, `files` (array of absolute paths) | Send files to a discovered device. |
| `accept` | `transfer` | Accept an incoming request. |
| `decline` | `transfer` | Decline an incoming request. |
| `cancel` | `transfer` | Stop a transfer in either direction. |
| `set_visibility` | `visible` (bool) | Let nearby phones see us. Off at startup. |
| `configure` | `name`, `download_dir` (either may be left out) | Change settings. Refused with `error` while a transfer runs. |
| `quit` | none | Clean up and exit. |

## Example

```json
{"backend":"quickshare","event":"ready","protocol":1,"name":"Cardputer","download_dir":"/home/pi/Downloads/Hopstone"}
{"backend":"quickshare","cmd":"discover","on":true}
{"backend":"quickshare","event":"device","id":"d1","name":"Pixel","kind":"phone","via":"wifi"}
{"backend":"quickshare","cmd":"send","transfer":"t1","device":"d1","files":["/home/pi/a.jpg"]}
{"backend":"quickshare","event":"waiting","transfer":"t1","pin":"4821"}
{"backend":"quickshare","event":"progress","transfer":"t1","direction":"send","done":524288,"total":1572309}
{"backend":"quickshare","event":"result","transfer":"t1","direction":"send","code":"done","reason":null,"message":"Sent","paths":[],"text":null}
```
