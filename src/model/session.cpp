/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "session.h"

#include "outcome.h"
#include "text.h"

#include <algorithm>
#include <utility>

#include <unistd.h>

namespace model {
namespace {

constexpr std::size_t kHomeItems = 3;
constexpr std::size_t kSettingsItems = 3;
constexpr std::size_t kMaxDevices = 256;
constexpr uint64_t kStopArmedMs = 3000;
constexpr uint64_t kTransferRefreshMs = 500;
constexpr const char* kDefaultDownloads = "/Downloads/Hopstone";

std::string shown_name(const std::string& raw, const char* fallback) {
    auto name = text::sanitize(raw, 64);
    return name.empty() ? fallback : name;
}

// Our own name, cut where the engine would cut it.
std::string own_name(const std::string& raw) {
    auto name = text::sanitize(raw);
    text::cut_to_bytes(name, Session::kMaxNameBytes);
    return text::sanitize(name);
}

// Outside text entry the keyboard's printed arrows work without Fn, and 4 is
// the same as ESC, as in the launcher and the template.
Key navigation_key(const KeyPress& press) {
    if (press.key != Key::Text || press.text.size() != 1) {
        return press.key;
    }
    switch (press.text.front()) {
    case 'f':
    case 'F':
        return Key::Up;
    case 'x':
    case 'X':
        return Key::Down;
    case 'z':
    case 'Z':
        return Key::Left;
    case 'c':
    case 'C':
        return Key::Right;
    case '4':
        return Key::Escape;
    default:
        return Key::Text;
    }
}

// 5 to 8 for the nav keys, 0 for anything else.
int nav_digit(const KeyPress& press) {
    if (press.key != Key::Text || press.text.size() != 1) {
        return 0;
    }
    const char digit = press.text.front();
    return digit >= '5' && digit <= '8' ? digit - '0' : 0;
}

bool repeats(const KeyPress& press, Page page) {
    if (page == Page::EditName) {
        return press.key == Key::Text || press.key == Key::Backspace;
    }
    const auto key = navigation_key(press);
    return key == Key::Up || key == Key::Down || key == Key::PageUp || key == Key::PageDown;
}

// The config file holds one value per line and trims spaces at the ends.
bool storable(const std::string& path) {
    return text::valid_utf8(path) && !path.empty() && path.back() != ' ' &&
           std::none_of(
               path.begin(), path.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20; });
}

std::size_t moved(std::size_t position, int delta, std::size_t count) {
    if (count == 0) {
        return 0;
    }
    const auto target = static_cast<long long>(position) + delta;
    return static_cast<std::size_t>(std::clamp(target, 0LL, static_cast<long long>(count) - 1));
}

} // namespace

int Transfer::percent() const {
    if (total == 0) {
        return 0;
    }
    return static_cast<int>(std::min(100.0, static_cast<double>(done) * 100.0 / static_cast<double>(total)));
}

Session::Session(SessionHost& host, std::string home, Settings settings)
    : host_(host), home_(std::move(home)), settings_(std::move(settings)) {
}

// ---------------------------------------------------------------------------
// Engine
// ---------------------------------------------------------------------------

void Session::engine_starting() {
    engine_state_ = EngineState::Starting;
    engine_message_.clear();
    engine_started_ms_ = now_ms_;
    configured_ = false;
    discovering_ = false;
    visible_ = false;
    devices_.clear();
    network_ = {};
    changed_ = true;
}

void Session::engine_failed(const std::string& message) {
    engine_down(message);
}

void Session::engine_exited() {
    if (engine_state_ != EngineState::Down) {
        engine_down(engine_message_.empty() ? "The transfer engine stopped unexpectedly." : engine_message_);
    }
}

void Session::engine_down(const std::string& message) {
    engine_state_ = EngineState::Down;
    engine_message_ = message;
    discovering_ = false;
    visible_ = false;
    devices_.clear();
    network_ = {};
    changed_ = true;

    if (page_ == Page::Transfer && transfer_) {
        outcome_ = {};
        outcome_.direction = transfer_->direction;
        outcome_.tone = Tone::Error;
        outcome_.title = "Transfer engine stopped";
        outcome_.detail =
            "The transfer with " + transfer_->peer + " did not finish. Restart the engine to try again.";
        outcome_.next = Outcome::Next::Restart;
        transfer_.reset();
        show(Page::Result);
        return;
    }
    if (page_ == Page::Devices || page_ == Page::WifiWarning) {
        resume_page_ = Page::Devices;
        show(Page::EngineDown);
    }
    else if (page_ == Page::Receive || page_ == Page::Request) {
        resume_page_ = Page::Receive;
        show(Page::EngineDown);
    }
}

void Session::restart_engine() {
    engine_starting();
    host_.start_engine();
}

void Session::sync_engine() {
    if (engine_state_ != EngineState::Ready) {
        return;
    }
    const bool discover = page_ == Page::Devices || page_ == Page::WifiWarning;
    const bool visible =
        page_ == Page::Receive || page_ == Page::Request ||
        (page_ == Page::Transfer && transfer_ && transfer_->direction == engine::Direction::Receive);
    if (discover != discovering_) {
        discovering_ = discover;
        devices_.clear();
        host_.send_command(engine::Discover{discover});
    }
    if (visible != visible_) {
        visible_ = visible;
        host_.send_command(engine::SetVisibility{visible});
    }
}

void Session::handle_event(const engine::Event& event) {
    std::visit([this](const auto& value) { on(value); }, event);
    changed_ = true;
    sync_engine();
}

void Session::handle_lost_message() {
    if (page_ != Page::Transfer || !transfer_) {
        return;
    }
    host_.send_command(engine::Cancel{transfer_->id});
    engine::Result result;
    result.transfer = transfer_->id;
    result.direction = transfer_->direction;
    result.reason = engine::FailureReason::Internal;
    result.message = "A message was too long to read.";
    finish(result, transfer_->peer);
}

void Session::on(const engine::Ready& event) {
    if (event.protocol != engine::kProtocolVersion) {
        engine_down("The transfer engine is a different version. Reinstall the app.");
        host_.kill_engine();
        return;
    }
    engine_state_ = EngineState::Ready;
    engine_message_.clear();
    engine_name_ = event.name;
    engine_download_dir_ = event.download_dir;
    if (!configured_) {
        configured_ = true;
        apply_settings();
    }
}

void Session::on(const engine::Network& event) {
    network_ = event;
}

void Session::on(const engine::Device& event) {
    if (!discovering_) {
        return;
    }
    NearbyDevice device{event.id, shown_name(event.name, "Unnamed device"), event.kind, event.via};
    const auto known = std::find_if(
        devices_.begin(), devices_.end(), [&](const NearbyDevice& item) { return item.id == event.id; });
    if (known != devices_.end()) {
        *known = std::move(device);
    }
    else if (devices_.size() < kMaxDevices) {
        devices_.push_back(std::move(device));
    }
    if (!find_device(focused_device_) && !devices_.empty()) {
        focused_device_ = devices_.front().id;
    }
}

void Session::on(const engine::Gone& event) {
    const auto gone = std::find_if(
        devices_.begin(), devices_.end(), [&](const NearbyDevice& item) { return item.id == event.id; });
    if (gone == devices_.end()) {
        return;
    }
    const auto name = gone->name;
    const auto position = static_cast<std::size_t>(gone - devices_.begin());
    devices_.erase(gone);
    if (event.id != focused_device_) {
        return;
    }
    focused_device_ = devices_.empty() ? std::string{} : devices_[std::min(position, devices_.size() - 1)].id;
    if (page_ == Page::WifiWarning) {
        show(Page::Devices);
        notify(name + " is no longer nearby.", Tone::Warning);
    }
}

void Session::on(const engine::Waiting& event) {
    if (transfer_ && transfer_->id == event.transfer && transfer_->phase == Transfer::Phase::Connecting) {
        transfer_->phase = Transfer::Phase::Waiting;
        transfer_->pin = text::sanitize(event.pin, 12);
    }
}

void Session::on(const engine::Request& event) {
    if (page_ != Page::Receive) {
        if (page_ != Page::Request || event.transfer != request_.transfer) {
            host_.send_command(engine::Decline{event.transfer});
        }
        return;
    }
    request_ = {};
    request_.transfer = event.transfer;
    request_.from = shown_name(event.from, "Unnamed device");
    request_.pin = text::sanitize(event.pin, 12);
    request_.preview = text::sanitize(event.preview.value_or(""), 200);
    request_.kind = event.kind;
    request_.bytes = event.bytes;
    request_.free_bytes = event.free_bytes;
    request_.fits = event.fits;
    request_.files.reserve(event.files.size());
    for (const auto& name : event.files) {
        request_.files.push_back(shown_name(name, "Unnamed file"));
    }
    guard_until_ms_ = now_ms_ + kRequestGuardMs;
    show(Page::Request);
}

void Session::on(const engine::Progress& event) {
    if (!transfer_ || transfer_->id != event.transfer) {
        return;
    }
    if (transfer_->phase != Transfer::Phase::Cancelling) {
        transfer_->phase = Transfer::Phase::Active;
    }
    transfer_->done = event.done;
    transfer_->total = event.total;
    transfer_->rate.add(now_ms_, event.done);
}

void Session::on(const engine::Result& event) {
    if (transfer_ && transfer_->id == event.transfer) {
        finish(event, transfer_->peer);
    }
    else if (page_ == Page::Request && request_.transfer == event.transfer) {
        finish(event, request_.from);
    }
}

void Session::on(const engine::Error& event) {
    const auto message = text::sanitize(event.message, 120);
    switch (event.code) {
    case engine::ErrorCode::Startup:
        engine_message_ =
            message.empty() ? "The transfer engine could not start." : "Could not start: " + message;
        return;
    case engine::ErrorCode::BluetoothOff:
        network_.bluetooth = false;
        // These pages already say so.
        if (page_ != Page::Home && page_ != Page::Devices && page_ != Page::Receive) {
            notify("Bluetooth is off. Phones cannot be found.", Tone::Warning);
        }
        return;
    case engine::ErrorCode::BadCommand:
    case engine::ErrorCode::Internal:
        notify(message.empty() ? "The transfer engine reported a problem." : message, Tone::Error);
        return;
    }
}

// ---------------------------------------------------------------------------
// Keys
// ---------------------------------------------------------------------------

bool Session::handle_key(const KeyPress& press, bool repeat) {
    if (repeat && !repeats(press, page_)) {
        return false;
    }
    changed_ = true;
    bool handled = false;
    if (page_ == Page::EditName) {
        handled = key_edit(press);
    }
    else {
        const auto key = navigation_key(press);
        const int nav = nav_digit(press);
        switch (page_) {
        case Page::Home:
            handled = key_home(key, nav);
            break;
        case Page::Files:
            handled = key_files(key, nav, press.text);
            break;
        case Page::Devices:
            handled = key_devices(key, nav);
            break;
        case Page::WifiWarning:
            handled = key_wifi_warning(key, nav);
            break;
        case Page::Transfer:
            handled = key_transfer(key);
            break;
        case Page::Receive:
            if (key == Key::Escape) {
                show(Page::Home);
                handled = true;
            }
            break;
        case Page::Request:
            handled = key_request(key, nav);
            break;
        case Page::Result:
            handled = key_result(key, nav);
            break;
        case Page::Settings:
            handled = key_settings(key, nav);
            break;
        case Page::Folder:
            handled = key_folder(key, nav);
            break;
        case Page::EngineDown:
            handled = key_engine_down(key, nav);
            break;
        case Page::EditName:
            break;
        }
    }
    sync_engine();
    return handled;
}

bool Session::key_home(Key key, int nav) {
    if (key == Key::Up || key == Key::Down) {
        home_cursor_ = moved(home_cursor_, key == Key::Up ? -1 : 1, kHomeItems);
        return true;
    }
    if (nav >= 5 && nav <= 7) {
        home_cursor_ = static_cast<std::size_t>(nav - 5);
    }
    else if (nav == 8 && engine_state_ == EngineState::Down) {
        restart_engine();
        return true;
    }
    else if (key != Key::Enter && key != Key::Right) {
        return false;
    }

    if (home_cursor_ == 0) {
        open_files();
    }
    else if (home_cursor_ == 1) {
        open_receive();
    }
    else {
        settings_cursor_ = 0;
        show(Page::Settings);
    }
    return true;
}

bool Session::move_browser(FileBrowser& browser, Key key) {
    switch (key) {
    case Key::Up:
        browser.move(-1);
        return true;
    case Key::Down:
        browser.move(1);
        return true;
    case Key::PageUp:
        browser.move(-kPageRows);
        return true;
    case Key::PageDown:
        browser.move(kPageRows);
        return true;
    case Key::Home:
        browser.move_to_start();
        return true;
    case Key::End:
        browser.move_to_end();
        return true;
    case Key::Left:
        browser.go_up();
        return true;
    default:
        return false;
    }
}

bool Session::key_files(Key key, int nav, const std::string& text) {
    if (move_browser(browser_, key)) {
        return true;
    }
    const auto* entry = browser_.selected();
    if (key == Key::Escape) {
        if (browser_.at_exit()) {
            show(Page::Home);
        }
        else {
            browser_.go_up();
        }
        return true;
    }
    if (entry && entry->directory && (key == Key::Enter || key == Key::Right)) {
        if (!browser_.open_selected()) {
            notify("That folder cannot be opened.", Tone::Warning);
        }
        return true;
    }
    if (entry && !entry->directory && (key == Key::Enter || text == " ")) {
        toggle_file(*entry);
        return true;
    }

    switch (nav) {
    case 5:
        browser_.toggle_hidden();
        return true;
    case 6:
        toggle_all();
        return true;
    case 7:
        selection_.clear();
        return true;
    case 8:
        if (selection_.empty()) {
            notify("Choose a file first.");
        }
        else {
            open_devices();
        }
        return true;
    default:
        return false;
    }
}

bool Session::key_devices(Key key, int nav) {
    if (key == Key::Escape) {
        show(Page::Files);
        return true;
    }
    if (devices_.empty()) {
        return false;
    }
    const auto move = [&](int delta) {
        focused_device_ = devices_[moved(device_cursor(), delta, devices_.size())].id;
        return true;
    };
    switch (key) {
    case Key::Up:
        return move(-1);
    case Key::Down:
        return move(1);
    case Key::PageUp:
        return move(-kPageRows);
    case Key::PageDown:
        return move(kPageRows);
    case Key::Enter:
        choose_device();
        return true;
    default:
        break;
    }
    if (nav == 8) {
        choose_device();
        return true;
    }
    return false;
}

bool Session::move_button(Key key) {
    if (key == Key::Left || key == Key::Right || key == Key::PageDown) {
        button_focus_ = key == Key::Left ? 0 : key == Key::Right ? 1 : 1 - button_focus_;
        return true;
    }
    return false;
}

bool Session::key_wifi_warning(Key key, int nav) {
    if (move_button(key)) {
        return true;
    }
    if (key == Key::Escape || (key == Key::Enter && button_focus_ == 0)) {
        show(Page::Devices);
        return true;
    }
    if (nav == 8 || key == Key::Enter) {
        if (const auto* device = chosen_device()) {
            send_to(*device);
        }
        return true;
    }
    return false;
}

bool Session::key_transfer(Key key) {
    if (key != Key::Escape) {
        return false;
    }
    press_cancel();
    return true;
}

bool Session::key_request(Key key, int nav) {
    // A key already on its way down when the request popped up must not answer it.
    if (now_ms_ < guard_until_ms_) {
        return true;
    }
    if (key == Key::Escape) {
        decline();
        return true;
    }
    if (request_.fits && move_button(key)) {
        return true;
    }
    if (key == Key::Enter) {
        if (button_focus_ == 1 && request_.fits) {
            accept();
        }
        else {
            decline();
        }
        return true;
    }
    if (nav == 8 && request_.fits) {
        accept();
        return true;
    }
    return false;
}

bool Session::key_result(Key key, int nav) {
    if (key == Key::Escape) {
        show(Page::Home);
        return true;
    }
    if (key == Key::Up || key == Key::Down) {
        if (key == Key::Down) {
            ++scroll_;
        }
        else if (scroll_ > 0) {
            --scroll_;
        }
        return true;
    }
    if (key != Key::Enter && nav != 8) {
        return false;
    }

    const bool sending = outcome_.direction == engine::Direction::Send;
    switch (outcome_.next) {
    case Outcome::Next::None:
        return false;
    case Outcome::Next::Restart:
        restart_engine();
        break;
    case Outcome::Next::Retry:
    case Outcome::Next::ReceiveMore:
        break;
    }
    if (sending) {
        open_devices();
    }
    else {
        open_receive();
    }
    return true;
}

bool Session::key_settings(Key key, int nav) {
    if (key == Key::Escape || key == Key::Left) {
        show(Page::Home);
        return true;
    }
    if (key == Key::Up || key == Key::Down) {
        settings_cursor_ = moved(settings_cursor_, key == Key::Up ? -1 : 1, kSettingsItems);
        return true;
    }
    if (key != Key::Enter && key != Key::Right && nav != 8) {
        return false;
    }
    if (settings_cursor_ == 0) {
        edit_text_ = own_name(device_name());
        show(Page::EditName);
    }
    else if (settings_cursor_ == 1) {
        folder_browser_.start(download_dir());
        show(Page::Folder);
    }
    else {
        settings_.dark_mode = !settings_.dark_mode;
        host_.save_settings(settings_);
    }
    return true;
}

bool Session::key_edit(const KeyPress& press) {
    switch (press.key) {
    case Key::Text:
        if (edit_text_.size() + press.text.size() <= kMaxNameBytes && text::valid_utf8(press.text) &&
            (press.text == " " || !text::sanitize(press.text).empty())) {
            edit_text_ += press.text;
        }
        return true;
    case Key::Backspace:
        text::pop_codepoint(edit_text_);
        return true;
    case Key::Escape:
        show(Page::Settings);
        return true;
    case Key::Enter: {
        const auto name = own_name(edit_text_);
        if (name.empty()) {
            notify("The name cannot be empty.", Tone::Warning);
            return true;
        }
        settings_.device_name = name;
        host_.save_settings(settings_);
        show(Page::Settings);
        apply_settings();
        return true;
    }
    default:
        return false;
    }
}

bool Session::key_folder(Key key, int nav) {
    if (move_browser(folder_browser_, key)) {
        return true;
    }
    if (key == Key::Escape) {
        if (folder_browser_.at_exit()) {
            show(Page::Settings);
        }
        else {
            folder_browser_.go_up();
        }
        return true;
    }
    if (key == Key::Enter || key == Key::Right) {
        if (folder_browser_.selected() && !folder_browser_.open_selected()) {
            notify("That folder cannot be opened.", Tone::Warning);
        }
        return true;
    }
    switch (nav) {
    case 5:
        folder_browser_.toggle_hidden();
        return true;
    case 6:
        set_folder(home_ + kDefaultDownloads);
        return true;
    case 8:
        if (!storable(folder_browser_.path())) {
            notify("That folder's name cannot be used.", Tone::Warning);
        }
        else if (::access(folder_browser_.path().c_str(), W_OK | X_OK) != 0) {
            notify("You cannot save files in that folder.", Tone::Warning);
        }
        else {
            set_folder(folder_browser_.path());
        }
        return true;
    default:
        return false;
    }
}

bool Session::key_engine_down(Key key, int nav) {
    if (key == Key::Escape) {
        show(Page::Home);
        return true;
    }
    if (key != Key::Enter && nav != 8) {
        return false;
    }
    restart_engine();
    // Starting can fail at once, which puts this page back with a new reason.
    if (engine_state_ != EngineState::Down) {
        show(resume_page_);
    }
    return true;
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------

void Session::show(Page page) {
    page_ = page;
    button_focus_ = 0;
    scroll_ = 0;
    changed_ = true;
}

void Session::open_files() {
    browser_.start(home_);
    show(Page::Files);
}

void Session::open_devices() {
    if (engine_state_ == EngineState::Down) {
        resume_page_ = Page::Devices;
        show(Page::EngineDown);
        return;
    }
    show(Page::Devices);
}

void Session::open_receive() {
    if (engine_state_ == EngineState::Down) {
        resume_page_ = Page::Receive;
        show(Page::EngineDown);
        return;
    }
    show(Page::Receive);
}

void Session::toggle_file(const FileEntry& entry) {
    const auto path = browser_.path_of(entry);
    if (selection_.contains(path)) {
        selection_.remove(path);
    }
    else if (!text::valid_utf8(path)) {
        notify("This name cannot be sent. Rename the file first.", Tone::Warning);
    }
    else if (::access(path.c_str(), R_OK) != 0) {
        notify("You do not have permission to read this file.", Tone::Warning);
    }
    else {
        selection_.add(path, entry.size);
    }
}

bool Session::folder_has_unselected() const {
    return std::any_of(browser_.entries().begin(), browser_.entries().end(), [&](const FileEntry& entry) {
        return !entry.directory && !selection_.contains(browser_.path_of(entry));
    });
}

void Session::toggle_all() {
    const bool select = folder_has_unselected();
    std::size_t skipped = 0;
    std::size_t added = 0;
    for (const auto& entry : browser_.entries()) {
        if (entry.directory) {
            continue;
        }
        const auto path = browser_.path_of(entry);
        if (!select) {
            selection_.remove(path);
        }
        else if (!text::valid_utf8(path) || ::access(path.c_str(), R_OK) != 0) {
            ++skipped;
        }
        else if (!selection_.contains(path)) {
            selection_.add(path, entry.size);
            ++added;
        }
    }
    if (select && added == 0) {
        // Only unreadable files were left, so the key means "none".
        for (const auto& entry : browser_.entries()) {
            selection_.remove(browser_.path_of(entry));
        }
    }
    if (skipped > 0) {
        notify(text::format_count(skipped, "file", "files") + " cannot be read and stayed out.",
               Tone::Warning);
    }
}

void Session::choose_device() {
    const auto dropped = selection_.refresh();
    if (selection_.empty()) {
        browser_.reload();
        show(Page::Files);
        notify("The chosen files no longer exist.", Tone::Warning);
        return;
    }
    if (dropped > 0) {
        notify(text::format_count(dropped, "file is", "files are") + " gone. Press again to send the rest.",
               Tone::Warning);
        return;
    }
    const auto* device = chosen_device();
    if (!device) {
        return;
    }
    if (!network_.lan ||
        (device->via == engine::Via::Bluetooth && selection_.bytes() > kBluetoothOnlyBytes)) {
        show(Page::WifiWarning);
        return;
    }
    send_to(*device);
}

void Session::send_to(const NearbyDevice& device) {
    Transfer transfer;
    transfer.id = "ui-" + std::to_string(next_transfer_++);
    transfer.peer = device.name;
    transfer.direction = engine::Direction::Send;
    transfer.files = selection_.count();
    transfer.total = selection_.bytes();
    // Before discovery goes off, while the engine still knows this device.
    host_.send_command(engine::Send{transfer.id, device.id, selection_.paths()});
    transfer_ = std::move(transfer);
    show(Page::Transfer);
}

void Session::accept() {
    Transfer transfer;
    transfer.id = request_.transfer;
    transfer.peer = request_.from;
    transfer.direction = engine::Direction::Receive;
    transfer.files = request_.files.size();
    transfer.total = request_.bytes;
    host_.send_command(engine::Accept{request_.transfer});
    transfer_ = std::move(transfer);
    show(Page::Transfer);
}

void Session::decline() {
    host_.send_command(engine::Decline{request_.transfer});
    show(Page::Receive);
    notify("Declined.");
}

void Session::press_cancel() {
    if (!transfer_ || transfer_->phase == Transfer::Phase::Cancelling) {
        return;
    }
    // Once data moves, one stray key must not throw away the progress.
    if (transfer_->phase == Transfer::Phase::Active && !stop_armed()) {
        transfer_->stop_armed_until_ms = now_ms_ + kStopArmedMs;
        return;
    }
    transfer_->phase = Transfer::Phase::Cancelling;
    transfer_->cancel_sent_ms = now_ms_;
    host_.send_command(engine::Cancel{transfer_->id});
}

void Session::finish(const engine::Result& result, const std::string& peer) {
    const auto files = transfer_ ? transfer_->files : request_.files.size();
    engine::Result checked = result;
    checked.direction = transfer_ ? transfer_->direction : engine::Direction::Receive;
    outcome_ = describe_result(checked, peer, files, home_);
    if (checked.direction == engine::Direction::Send && checked.code == engine::ResultCode::Done) {
        selection_.clear();
    }
    transfer_.reset();
    show(Page::Result);
}

void Session::set_folder(const std::string& path) {
    settings_.download_dir = path;
    host_.save_settings(settings_);
    show(Page::Settings);
    apply_settings();
}

void Session::apply_settings() {
    if (engine_state_ != EngineState::Ready) {
        return;
    }
    engine::Configure configure;
    if (const auto name = device_name(); name != engine_name_) {
        configure.name = name;
    }
    if (!settings_.download_dir.empty() && settings_.download_dir != engine_download_dir_) {
        configure.download_dir = settings_.download_dir;
    }
    if (configure.name || configure.download_dir) {
        host_.send_command(configure);
    }
}

void Session::tick(uint64_t now_ms) {
    now_ms_ = now_ms;
    if (engine_state_ == EngineState::Starting && now_ms - engine_started_ms_ >= kStartTimeoutMs) {
        engine_down("The transfer engine does not answer.");
        host_.kill_engine();
    }
    if (page_ != Page::Transfer || !transfer_) {
        return;
    }
    if (transfer_->phase == Transfer::Phase::Cancelling &&
        now_ms - transfer_->cancel_sent_ms >= kCancelTimeoutMs) {
        engine_down("The transfer engine does not answer.");
        host_.kill_engine();
        return;
    }
    if (now_ms - last_refresh_ms_ >= kTransferRefreshMs) {
        last_refresh_ms_ = now_ms;
        changed_ = true;
    }
}

void Session::limit_scroll(std::size_t last) {
    scroll_ = std::min(scroll_, last);
}

void Session::notify(std::string message, Tone tone) {
    notice_ = Notice{std::move(message), tone};
}

// ---------------------------------------------------------------------------
// State for the views
// ---------------------------------------------------------------------------

bool Session::take_changed() {
    return std::exchange(changed_, false);
}

std::optional<Notice> Session::take_notice() {
    return std::exchange(notice_, std::nullopt);
}

Page Session::page() const {
    return page_;
}

std::string Session::title() const {
    switch (page_) {
    case Page::Home:
        return "Hopstone";
    case Page::Files:
        return text::sanitize(text::abbreviate_home(browser_.path(), home_));
    case Page::Devices:
        return "Send to";
    case Page::WifiWarning:
        return "Wi-Fi will drop";
    case Page::Transfer:
        return transfer_ && transfer_->direction == engine::Direction::Receive ? "Receiving" : "Sending";
    case Page::Receive:
        return "Receive";
    case Page::Request:
        return "Incoming";
    case Page::Result:
        return outcome_.direction == engine::Direction::Receive ? "Receive" : "Send";
    case Page::Settings:
        return "Settings";
    case Page::EditName:
        return "Device name";
    case Page::Folder:
        return text::sanitize(text::abbreviate_home(folder_browser_.path(), home_));
    case Page::EngineDown:
        return "Hopstone";
    }
    return {};
}

NavHints Session::hints() const {
    NavHints hints;
    const auto set = [&](int digit, std::string action, const char* extra = nullptr) {
        auto& slot = hints.slots[static_cast<std::size_t>(digit - 4)];
        slot.key = std::to_string(digit);
        if (digit == 4) {
            slot.key = "ESC 4";
        }
        else if (extra) {
            slot.key += std::string(" ") + extra;
        }
        slot.action = std::move(action);
    };

    switch (page_) {
    case Page::Home:
        set(4, "Exit");
        set(5, "Send");
        set(6, "Receive");
        set(7, "Settings");
        if (engine_state_ == EngineState::Down) {
            set(8, "Restart");
        }
        break;
    case Page::Files: {
        set(4, browser_.at_exit() ? "Home" : "Up");
        set(5, browser_.hidden_shown() ? "Hide" : "Hidden");
        const bool any_file = std::any_of(browser_.entries().begin(),
                                          browser_.entries().end(),
                                          [](const FileEntry& entry) { return !entry.directory; });
        if (any_file) {
            set(6, folder_has_unselected() ? "All" : "None");
        }
        if (!selection_.empty()) {
            set(7, "Clear");
            set(8, "Next");
        }
        break;
    }
    case Page::Devices:
        set(4, "Files");
        if (!devices_.empty()) {
            set(8, "Send", "OK");
        }
        break;
    case Page::WifiWarning:
        set(4, "Back");
        set(8, "Send");
        break;
    case Page::Transfer:
        if (transfer_ && transfer_->phase != Transfer::Phase::Cancelling) {
            set(4, stop_armed() ? "Stop?" : "Cancel");
        }
        break;
    case Page::Receive:
        set(4, "Home");
        break;
    case Page::Request:
        set(4, "Decline");
        if (request_.fits) {
            set(8, "Accept");
        }
        break;
    case Page::Result:
        set(4, "Home");
        switch (outcome_.next) {
        case Outcome::Next::None:
            break;
        case Outcome::Next::Retry:
            set(8, "Retry", "OK");
            break;
        case Outcome::Next::ReceiveMore:
            set(8, "Receive", "OK");
            break;
        case Outcome::Next::Restart:
            set(8, "Restart", "OK");
            break;
        }
        break;
    case Page::Settings:
        set(4, "Home");
        set(8, "Change", "OK");
        break;
    case Page::EditName:
        hints.typing = true;
        hints.slots[0] = {"ESC", "Cancel"};
        hints.slots[4] = {"OK", "Save"};
        break;
    case Page::Folder:
        set(4, folder_browser_.at_exit() ? "Cancel" : "Up");
        set(5, folder_browser_.hidden_shown() ? "Hide" : "Hidden");
        set(6, "Default");
        set(8, "Use this");
        break;
    case Page::EngineDown:
        set(4, "Home");
        set(8, "Restart", "OK");
        break;
    }
    return hints;
}

EngineState Session::engine_state() const {
    return engine_state_;
}

const std::string& Session::engine_message() const {
    return engine_message_;
}

const engine::Network& Session::network() const {
    return network_;
}

const std::string& Session::home() const {
    return home_;
}

const Settings& Session::settings() const {
    return settings_;
}

std::string Session::device_name() const {
    const auto saved = own_name(settings_.device_name);
    return saved.empty() ? engine_name_ : saved;
}

std::string Session::download_dir() const {
    if (!settings_.download_dir.empty()) {
        return settings_.download_dir;
    }
    return engine_download_dir_.empty() ? home_ + kDefaultDownloads : engine_download_dir_;
}

uint64_t Session::now() const {
    return now_ms_;
}

std::size_t Session::home_cursor() const {
    return home_cursor_;
}

std::size_t Session::settings_cursor() const {
    return settings_cursor_;
}

std::size_t Session::button_focus() const {
    return button_focus_;
}

std::size_t Session::scroll() const {
    return scroll_;
}

const std::string& Session::edit_text() const {
    return edit_text_;
}

const FileBrowser& Session::browser() const {
    return browser_;
}

const FileBrowser& Session::folder_browser() const {
    return folder_browser_;
}

const FileSelection& Session::selection() const {
    return selection_;
}

const std::vector<NearbyDevice>& Session::devices() const {
    return devices_;
}

std::size_t Session::device_cursor() const {
    const auto* device = chosen_device();
    return device ? static_cast<std::size_t>(device - devices_.data()) : 0;
}

const NearbyDevice* Session::find_device(const std::string& id) const {
    const auto found = std::find_if(
        devices_.begin(), devices_.end(), [&](const NearbyDevice& item) { return item.id == id; });
    return found == devices_.end() ? nullptr : &*found;
}

const NearbyDevice* Session::chosen_device() const {
    return find_device(focused_device_);
}

const IncomingRequest& Session::request() const {
    return request_;
}

const Transfer& Session::transfer() const {
    static const Transfer kNone;
    return transfer_ ? *transfer_ : kNone;
}

const Outcome& Session::outcome() const {
    return outcome_;
}

bool Session::stop_armed() const {
    return transfer_ && transfer_->phase == Transfer::Phase::Active &&
           now_ms_ < transfer_->stop_armed_until_ms;
}

} // namespace model
