/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// The messages of docs/PROTOCOL.md. Strings are valid UTF-8 but otherwise
// exactly as the engine sent them: sanitize them before drawing.
namespace engine {

constexpr int kProtocolVersion = 1;

enum class DeviceKind {
    Phone,
    Tablet,
    Laptop,
    Unknown,
};

enum class Via {
    Wifi,
    Bluetooth,
};

enum class PayloadKind {
    Files,
    Text,
    Link,
    Wifi,
};

enum class Direction {
    Send,
    Receive,
};

enum class ResultCode {
    Done,
    Declined,
    Cancelled,
    Failed,
};

enum class FailureReason {
    None,
    Disconnected,
    NeedsWifi,
    NoSpace,
    NotFound,
    Busy,
    Internal,
};

enum class ErrorCode {
    BadCommand,
    BluetoothOff,
    Startup,
    Internal,
};

struct Ready {
    int protocol{0};
    std::string name;
    std::string download_dir;
};

struct Network {
    std::optional<std::string> wifi;
    bool lan{false};
    bool bluetooth{false};
};

struct Device {
    std::string id;
    std::string name;
    DeviceKind kind{DeviceKind::Unknown};
    Via via{Via::Wifi};
};

struct Gone {
    std::string id;
};

struct Waiting {
    std::string transfer;
    std::string pin;
};

struct Request {
    std::string transfer;
    std::string from;
    PayloadKind kind{PayloadKind::Files};
    std::string pin;
    std::vector<std::string> files;
    uint64_t bytes{0};
    std::optional<std::string> preview;
    uint64_t free_bytes{0};
    bool fits{false};
};

struct Progress {
    std::string transfer;
    Direction direction{Direction::Send};
    uint64_t done{0};
    uint64_t total{0};
};

struct Result {
    std::string transfer;
    Direction direction{Direction::Send};
    ResultCode code{ResultCode::Failed};
    FailureReason reason{FailureReason::None};
    std::string message;
    std::vector<std::string> paths;
    std::optional<std::string> text;
};

struct Error {
    ErrorCode code{ErrorCode::Internal};
    std::string message;
};

using Event = std::variant<Ready, Network, Device, Gone, Waiting, Request, Progress, Result, Error>;

struct ParseResult {
    std::optional<Event> event;
    // Why a line gave no event. Unknown events are allowed by the protocol and only logged.
    std::string ignored;
};

ParseResult parse_event(std::string_view line);

struct Discover {
    bool on{false};
};

struct Send {
    std::string transfer;
    std::string device;
    std::vector<std::string> files;
};

struct Accept {
    std::string transfer;
};

struct Decline {
    std::string transfer;
};

struct Cancel {
    std::string transfer;
};

struct SetVisibility {
    bool visible{false};
};

struct Configure {
    std::optional<std::string> name;
    std::optional<std::string> download_dir;
};

using Command = std::variant<Discover, Send, Accept, Decline, Cancel, SetVisibility, Configure>;

// One JSON line, including the newline.
std::string encode_command(const Command& command);

} // namespace engine
