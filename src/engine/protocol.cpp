/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "protocol.h"

#include "text.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <limits>

namespace engine {
namespace {

using Json = nlohmann::json;

constexpr const char* kBackend = "quickshare";

const Json* find(const Json& object, const char* key) {
    const auto found = object.find(key);
    return found == object.end() ? nullptr : &*found;
}

std::string string_of(const Json& object, const char* key) {
    const auto* value = find(object, key);
    return value && value->is_string() ? value->get<std::string>() : std::string{};
}

std::optional<std::string> optional_string(const Json& object, const char* key) {
    const auto* value = find(object, key);
    return value && value->is_string() ? std::optional<std::string>(value->get<std::string>()) : std::nullopt;
}

std::optional<bool> optional_bool(const Json& object, const char* key) {
    const auto* value = find(object, key);
    return value && value->is_boolean() ? std::optional<bool>(value->get<bool>()) : std::nullopt;
}

uint64_t bytes_of(const Json& object, const char* key) {
    const auto* value = find(object, key);
    if (!value) {
        return 0;
    }
    if (value->is_number_unsigned()) {
        return value->get<uint64_t>();
    }
    if (value->is_number_float()) {
        const auto number = value->get<double>();
        if (!(number > 0.0)) {
            return 0;
        }
        return number >= 18446744073709551615.0 ? std::numeric_limits<uint64_t>::max()
                                                : static_cast<uint64_t>(number);
    }
    return 0;
}

std::vector<std::string> strings_of(const Json& object, const char* key) {
    std::vector<std::string> result;
    const auto* value = find(object, key);
    if (value && value->is_array()) {
        for (const auto& item : *value) {
            if (item.is_string()) {
                result.push_back(item.get<std::string>());
            }
        }
    }
    return result;
}

DeviceKind device_kind(const std::string& value) {
    if (value == "phone") {
        return DeviceKind::Phone;
    }
    if (value == "tablet") {
        return DeviceKind::Tablet;
    }
    return value == "laptop" ? DeviceKind::Laptop : DeviceKind::Unknown;
}

PayloadKind payload_kind(const std::string& value) {
    if (value == "text") {
        return PayloadKind::Text;
    }
    if (value == "link") {
        return PayloadKind::Link;
    }
    return value == "wifi" ? PayloadKind::Wifi : PayloadKind::Files;
}

Direction direction_of(const Json& object) {
    return string_of(object, "direction") == "receive" ? Direction::Receive : Direction::Send;
}

ResultCode result_code(const std::string& value) {
    if (value == "done") {
        return ResultCode::Done;
    }
    if (value == "declined") {
        return ResultCode::Declined;
    }
    return value == "cancelled" ? ResultCode::Cancelled : ResultCode::Failed;
}

FailureReason failure_reason(const std::string& value) {
    if (value == "disconnected") {
        return FailureReason::Disconnected;
    }
    if (value == "needs_wifi") {
        return FailureReason::NeedsWifi;
    }
    if (value == "no_space") {
        return FailureReason::NoSpace;
    }
    if (value == "not_found") {
        return FailureReason::NotFound;
    }
    return value == "busy" ? FailureReason::Busy : FailureReason::Internal;
}

ErrorCode error_code(const std::string& value) {
    if (value == "bad_command") {
        return ErrorCode::BadCommand;
    }
    if (value == "bluetooth_off") {
        return ErrorCode::BluetoothOff;
    }
    return value == "startup" ? ErrorCode::Startup : ErrorCode::Internal;
}

ParseResult ignored(std::string why) {
    return {std::nullopt, std::move(why)};
}

ParseResult parsed(Event event) {
    return {std::move(event), {}};
}

template <typename... Visitors> struct Overloaded : Visitors... {
    using Visitors::operator()...;
};
template <typename... Visitors> Overloaded(Visitors...) -> Overloaded<Visitors...>;

} // namespace

ParseResult parse_event(std::string_view line) {
    // One bad byte in a file name must not lose the whole message.
    const Json message = Json::parse(model::text::repair_utf8(line), nullptr, false);
    if (!message.is_object()) {
        return ignored("not a JSON object");
    }
    if (string_of(message, "backend") != kBackend) {
        return ignored("unknown backend");
    }

    const auto name = string_of(message, "event");
    if (name == "ready") {
        Ready ready;
        const auto protocol = bytes_of(message, "protocol");
        ready.protocol = protocol > 1000 ? 0 : static_cast<int>(protocol);
        ready.name = string_of(message, "name");
        ready.download_dir = string_of(message, "download_dir");
        return parsed(std::move(ready));
    }
    if (name == "network") {
        Network network;
        network.wifi = optional_string(message, "wifi");
        network.lan = optional_bool(message, "lan").value_or(false);
        network.bluetooth = optional_bool(message, "bluetooth").value_or(false);
        return parsed(std::move(network));
    }
    if (name == "error") {
        return parsed(Error{error_code(string_of(message, "code")), string_of(message, "message")});
    }
    if (name == "device" || name == "gone") {
        auto id = string_of(message, "id");
        if (id.empty()) {
            return ignored(name + " without id");
        }
        if (name == "gone") {
            return parsed(Gone{std::move(id)});
        }
        Device device;
        device.id = std::move(id);
        device.name = string_of(message, "name");
        device.kind = device_kind(string_of(message, "kind"));
        // An unknown link is treated as Bluetooth, which leads to a warning rather than a surprise.
        device.via = string_of(message, "via") == "wifi" ? Via::Wifi : Via::Bluetooth;
        return parsed(std::move(device));
    }

    if (name != "waiting" && name != "request" && name != "progress" && name != "result") {
        return ignored("unknown event");
    }
    auto transfer = string_of(message, "transfer");
    if (transfer.empty()) {
        return ignored(name + " without transfer");
    }
    if (name == "waiting") {
        return parsed(Waiting{std::move(transfer), string_of(message, "pin")});
    }
    if (name == "progress") {
        return parsed(Progress{std::move(transfer),
                               direction_of(message),
                               bytes_of(message, "done"),
                               bytes_of(message, "total")});
    }
    if (name == "request") {
        Request request;
        request.transfer = std::move(transfer);
        request.from = string_of(message, "from");
        request.kind = payload_kind(string_of(message, "kind"));
        request.pin = string_of(message, "pin");
        request.files = strings_of(message, "files");
        request.bytes = bytes_of(message, "bytes");
        request.preview = optional_string(message, "preview");
        request.free_bytes = bytes_of(message, "free_bytes");
        request.fits = optional_bool(message, "fits").value_or(request.bytes <= request.free_bytes);
        return parsed(std::move(request));
    }

    Result result;
    result.transfer = std::move(transfer);
    result.direction = direction_of(message);
    result.code = result_code(string_of(message, "code"));
    if (result.code == ResultCode::Failed) {
        result.reason = failure_reason(string_of(message, "reason"));
    }
    result.message = string_of(message, "message");
    result.paths = strings_of(message, "paths");
    result.text = optional_string(message, "text");
    return parsed(std::move(result));
}

std::string encode_command(const Command& command) {
    Json message = {{"backend", kBackend}};
    std::visit(Overloaded{
                   [&](const Discover& value) {
                       message["cmd"] = "discover";
                       message["on"] = value.on;
                   },
                   [&](const Send& value) {
                       message["cmd"] = "send";
                       message["transfer"] = value.transfer;
                       message["device"] = value.device;
                       message["files"] = value.files;
                   },
                   [&](const Accept& value) {
                       message["cmd"] = "accept";
                       message["transfer"] = value.transfer;
                   },
                   [&](const Decline& value) {
                       message["cmd"] = "decline";
                       message["transfer"] = value.transfer;
                   },
                   [&](const Cancel& value) {
                       message["cmd"] = "cancel";
                       message["transfer"] = value.transfer;
                   },
                   [&](const SetVisibility& value) {
                       message["cmd"] = "set_visibility";
                       message["visible"] = value.visible;
                   },
                   [&](const Configure& value) {
                       message["cmd"] = "configure";
                       if (value.name) {
                           message["name"] = *value.name;
                       }
                       if (value.download_dir) {
                           message["download_dir"] = *value.download_dir;
                       }
                   },
               },
               command);
    // Replace, not throw: a file name on disk may hold bytes that JSON cannot carry.
    return message.dump(-1, ' ', false, Json::error_handler_t::replace) + "\n";
}

} // namespace engine
