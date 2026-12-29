/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "outcome.h"

#include "text.h"

namespace model {
namespace {

using engine::Direction;
using engine::FailureReason;
using engine::ResultCode;

std::string folder_of(const std::string& path) {
    const auto slash = path.find_last_of('/');
    if (slash == std::string::npos) {
        return {};
    }
    return slash == 0 ? "/" : path.substr(0, slash);
}

void describe_failure(Outcome& outcome, const engine::Result& result, const std::string& peer) {
    const bool sending = result.direction == Direction::Send;
    outcome.tone = Tone::Error;
    outcome.next = sending ? Outcome::Next::Retry : Outcome::Next::ReceiveMore;

    switch (result.reason) {
    case FailureReason::Disconnected:
        outcome.title = "Connection lost";
        outcome.detail =
            "The link to " + peer + " dropped or could not be opened. Keep both devices close together.";
        return;
    case FailureReason::NeedsWifi:
        outcome.title = "Wi-Fi needed";
        outcome.detail = "This is too large for Bluetooth and no Wi-Fi link could be made. Join the same "
                         "Wi-Fi as the phone.";
        return;
    case FailureReason::NoSpace:
        outcome.title = "Not enough space";
        if (sending) {
            outcome.detail = peer + " does not have room for these files.";
        }
        else {
            outcome.detail = "The files do not fit in the download folder. Free some space or choose another "
                             "folder in Settings.";
        }
        return;
    case FailureReason::NotFound:
        outcome.title = sending ? "Not found" : "Device gone";
        outcome.detail = sending ? peer + " is no longer nearby, or a file was moved or deleted."
                                 : peer + " is no longer nearby.";
        return;
    case FailureReason::Busy:
        outcome.title = "Busy";
        outcome.detail = "Another transfer is running. Wait for it to end, then try again.";
        return;
    case FailureReason::None:
    case FailureReason::Internal:
        break;
    }
    outcome.title = "Transfer failed";
    const auto message = text::sanitize(result.message, 120);
    outcome.detail =
        message.empty() ? "Something went wrong in the transfer engine." : "The engine said: " + message;
}

} // namespace

Outcome describe_result(const engine::Result& result,
                        const std::string& peer,
                        std::size_t files,
                        const std::string& home) {
    Outcome outcome;
    outcome.direction = result.direction;
    const bool sending = result.direction == Direction::Send;

    switch (result.code) {
    case ResultCode::Failed:
        describe_failure(outcome, result, peer);
        return outcome;
    case ResultCode::Declined:
        outcome.tone = Tone::Warning;
        outcome.title = "Declined";
        outcome.detail = sending ? peer + " did not accept the files." : "The transfer was declined.";
        outcome.next = sending ? Outcome::Next::Retry : Outcome::Next::ReceiveMore;
        return outcome;
    case ResultCode::Cancelled:
        outcome.tone = Tone::Warning;
        outcome.title = "Cancelled";
        outcome.detail = "The transfer with " + peer + " was stopped before it finished.";
        outcome.next = sending ? Outcome::Next::Retry : Outcome::Next::ReceiveMore;
        return outcome;
    case ResultCode::Done:
        break;
    }

    outcome.tone = Tone::Success;
    if (sending) {
        outcome.title = "Sent";
        outcome.detail = text::format_count(files, "file", "files") + " sent to " + peer + ".";
        return outcome;
    }

    outcome.next = Outcome::Next::ReceiveMore;
    if (result.text) {
        // Long enough for any note, short enough to draw quickly.
        constexpr std::size_t kShownText = 4000;
        outcome.text = text::sanitize(*result.text, kShownText, text::Lines::Multi);
        outcome.title = "Received from " + peer;
    }
    for (const auto& path : result.paths) {
        outcome.files.push_back(text::sanitize(text::file_name(path)));
    }
    if (!outcome.files.empty()) {
        outcome.title = "Saved " + text::format_count(outcome.files.size(), "file", "files");
        outcome.folder = text::sanitize(text::abbreviate_home(folder_of(result.paths.front()), home));
    }
    else if (!result.text) {
        outcome.title = "Received";
        outcome.detail = "The transfer from " + peer + " finished.";
    }
    return outcome;
}

} // namespace model
