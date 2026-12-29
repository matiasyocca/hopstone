/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "check.h"
#include "session.h"
#include "temporary_folder.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <variant>
#include <vector>

using namespace model;

namespace {

class Host : public SessionHost {
public:
    void send_command(const engine::Command& command) override {
        commands.push_back(command);
    }
    void start_engine() override {
        ++starts;
    }
    void kill_engine() override {
        ++kills;
    }
    void save_settings(const Settings& settings) override {
        saved.push_back(settings);
    }

    template <typename T> std::vector<T> all() const {
        std::vector<T> result;
        for (const auto& command : commands) {
            if (const auto* value = std::get_if<T>(&command)) {
                result.push_back(*value);
            }
        }
        return result;
    }

    std::vector<engine::Command> commands;
    std::vector<Settings> saved;
    int starts{0};
    int kills{0};
};

struct Fixture {
    explicit Fixture(Settings settings = {}) {
        small = folder.file("a.txt", 100);
        large = folder.file("b.bin", 2 * 1024 * 1024);
        session = std::make_unique<Session>(host, folder.path(), std::move(settings));
        session->tick(1);
        session->engine_starting();
    }

    void ready(bool lan = true) {
        session->handle_event(engine::Ready{1, "Cardputer", folder.path() + "/Downloads/Hopstone"});
        engine::Network network;
        network.wifi = lan ? std::optional<std::string>("Home") : std::nullopt;
        network.lan = lan;
        network.bluetooth = true;
        session->handle_event(network);
    }

    void press(const std::string& text) {
        session->handle_key({Key::Text, text});
    }
    void press(Key key) {
        session->handle_key({key, {}});
    }
    void wait(uint64_t milliseconds) {
        now += milliseconds;
        session->tick(now);
    }

    // Home, Files, choose files, Devices, one device found.
    void to_devices(bool both = false, engine::Via via = engine::Via::Wifi) {
        press("5");
        press(Key::Enter);
        if (both) {
            press(Key::Down);
            press(Key::Enter);
        }
        press("8");
        session->handle_event(engine::Device{"d1", "Pixel", engine::DeviceKind::Phone, via});
    }

    std::string sending() {
        to_devices();
        press(Key::Enter);
        return host.all<engine::Send>().back().transfer;
    }

    void request(bool fits = true, const std::string& id = "in-1") {
        engine::Request value;
        value.transfer = id;
        value.from = "Pixel";
        value.pin = "4821";
        value.files = {"x.jpg"};
        value.bytes = 50;
        value.free_bytes = fits ? 100 : 10;
        value.fits = fits;
        session->handle_event(value);
    }

    void result(const std::string& id,
                engine::ResultCode code,
                engine::FailureReason reason = engine::FailureReason::None) {
        engine::Result value;
        value.transfer = id;
        value.code = code;
        value.reason = reason;
        session->handle_event(value);
    }

    TemporaryFolder folder;
    std::string small;
    std::string large;
    Host host;
    std::unique_ptr<Session> session;
    uint64_t now{1};
};

} // namespace

TEST(discovery_is_on_only_while_choosing_a_device) {
    Fixture f;
    f.ready();
    CHECK(f.host.commands.empty());
    f.to_devices();
    CHECK_EQ(f.host.all<engine::Discover>().size(), std::size_t{1});
    CHECK(f.host.all<engine::Discover>().back().on);
    f.press(Key::Escape);
    CHECK(f.session->page() == Page::Files);
    CHECK(!f.host.all<engine::Discover>().back().on);
    CHECK(f.session->devices().empty());
}

TEST(sending_goes_before_discovery_ends) {
    Fixture f;
    f.ready();
    f.to_devices(true);
    f.press(Key::Enter);
    CHECK_EQ(f.host.commands.size(), std::size_t{3});
    const auto* send = std::get_if<engine::Send>(&f.host.commands.at(1));
    CHECK(send != nullptr);
    CHECK_EQ(send->device, "d1");
    CHECK_EQ(send->files.size(), std::size_t{2});
    CHECK_EQ(send->files.front(), f.small);
    CHECK(std::holds_alternative<engine::Discover>(f.host.commands.at(2)));
}

TEST(waiting_progress_and_done) {
    Fixture f;
    f.ready();
    const auto id = f.sending();
    CHECK(f.session->transfer().phase == Transfer::Phase::Connecting);
    f.session->handle_event(engine::Waiting{"other", "1111"});
    CHECK_EQ(f.session->transfer().pin, "");
    f.session->handle_event(engine::Waiting{id, "4821"});
    CHECK_EQ(f.session->transfer().pin, "4821");
    f.session->handle_event(engine::Progress{id, engine::Direction::Send, 25, 100});
    CHECK_EQ(f.session->transfer().percent(), 25);
    f.result(id, engine::ResultCode::Done);
    CHECK(f.session->page() == Page::Result);
    CHECK_EQ(f.session->outcome().title, "Sent");
    CHECK(f.session->selection().empty());
    CHECK(f.session->outcome().next == Outcome::Next::None);
}

TEST(percent_never_leaves_its_range) {
    Transfer transfer;
    CHECK_EQ(transfer.percent(), 0);
    transfer.done = 500;
    transfer.total = 100;
    CHECK_EQ(transfer.percent(), 100);
    transfer.done = transfer.total = UINT64_MAX;
    CHECK_EQ(transfer.percent(), 100);
}

TEST(no_shared_wifi_needs_a_confirmation) {
    Fixture f;
    f.ready(false);
    f.to_devices();
    f.press(Key::Enter);
    CHECK(f.session->page() == Page::WifiWarning);
    f.press(Key::Enter); // The first button is the safe one.
    CHECK(f.session->page() == Page::Devices);
    CHECK(f.host.all<engine::Send>().empty());
    f.press("8");
    f.press(Key::Right);
    f.press(Key::Enter);
    CHECK_EQ(f.host.all<engine::Send>().size(), std::size_t{1});
}

TEST(bluetooth_devices_warn_only_above_one_mebibyte) {
    Fixture small;
    small.ready();
    small.to_devices(false, engine::Via::Bluetooth);
    small.press(Key::Enter);
    CHECK(small.session->page() == Page::Transfer);

    Fixture large;
    large.ready();
    large.to_devices(true, engine::Via::Bluetooth);
    large.press(Key::Enter);
    CHECK(large.session->page() == Page::WifiWarning);
    large.press("8");
    CHECK(large.session->page() == Page::Transfer);
}

TEST(network_is_assumed_unsafe_until_the_engine_reports_it) {
    Fixture f;
    f.session->handle_event(engine::Ready{1, "Cardputer", "/x"});
    f.to_devices();
    f.press(Key::Enter);
    CHECK(f.session->page() == Page::WifiWarning);
}

TEST(a_device_that_leaves_during_the_warning_is_not_sent_to) {
    Fixture f;
    f.ready(false);
    f.to_devices();
    f.session->handle_event(engine::Device{"d2", "Tablet", engine::DeviceKind::Tablet, engine::Via::Wifi});
    f.press(Key::Enter);
    f.session->handle_event(engine::Gone{"d1"});
    CHECK(f.session->page() == Page::Devices);
    f.press("8");
    f.press("8");
    CHECK_EQ(f.host.all<engine::Send>().back().device, "d2");
}

TEST(the_cursor_stays_on_its_device_when_the_list_changes) {
    Fixture f;
    f.ready();
    f.to_devices();
    for (const char* id : {"d2", "d3"}) {
        f.session->handle_event(engine::Device{id, id, engine::DeviceKind::Phone, engine::Via::Wifi});
    }
    f.press(Key::Down);
    f.session->handle_event(engine::Gone{"d1"});
    CHECK_EQ(f.session->chosen_device()->id, "d2");
    f.session->handle_event(engine::Device{"d2", "Renamed", engine::DeviceKind::Phone, engine::Via::Wifi});
    CHECK_EQ(f.session->devices().size(), std::size_t{2});
    CHECK_EQ(f.session->chosen_device()->name, "Renamed");
}

TEST(files_that_vanished_are_not_sent_silently) {
    Fixture f;
    f.ready();
    f.to_devices(true);
    std::filesystem::remove(f.large);
    f.press(Key::Enter);
    CHECK(f.host.all<engine::Send>().empty());
    CHECK(f.session->take_notice().has_value());
    f.press(Key::Enter);
    CHECK_EQ(f.host.all<engine::Send>().back().files.size(), std::size_t{1});
}

TEST(a_running_transfer_needs_two_presses_to_cancel) {
    Fixture f;
    f.ready();
    const auto id = f.sending();
    f.session->handle_event(engine::Progress{id, engine::Direction::Send, 10, 100});
    f.press(Key::Escape);
    CHECK(f.host.all<engine::Cancel>().empty());
    f.wait(4000);
    f.press(Key::Escape); // Too late: this arms it again.
    CHECK(f.host.all<engine::Cancel>().empty());
    f.press("4");
    CHECK_EQ(f.host.all<engine::Cancel>().size(), std::size_t{1});
    CHECK_EQ(f.host.all<engine::Cancel>().back().transfer, id);
    CHECK(!f.session->stop_armed());
    f.press(Key::Escape);
    CHECK_EQ(f.host.all<engine::Cancel>().size(), std::size_t{1});
    f.result(id, engine::ResultCode::Cancelled);
    CHECK_EQ(f.session->outcome().title, "Cancelled");
    CHECK_EQ(f.session->selection().count(), std::size_t{1});
}

TEST(a_waiting_transfer_cancels_at_once) {
    Fixture f;
    f.ready();
    const auto id = f.sending();
    f.session->handle_event(engine::Waiting{id, "1"});
    f.press(Key::Escape);
    CHECK_EQ(f.host.all<engine::Cancel>().size(), std::size_t{1});
}

TEST(an_unanswered_cancel_ends_the_engine) {
    Fixture f;
    f.ready();
    f.sending();
    f.press(Key::Escape);
    f.wait(9000);
    CHECK_EQ(f.host.kills, 0);
    f.wait(2000);
    CHECK_EQ(f.host.kills, 1);
    CHECK(f.session->page() == Page::Result);
    CHECK(f.session->outcome().next == Outcome::Next::Restart);
}

TEST(visibility_follows_the_receive_screen) {
    Fixture f;
    f.ready();
    f.press("6");
    CHECK(f.host.all<engine::SetVisibility>().back().visible);
    f.press(Key::Escape);
    CHECK(!f.host.all<engine::SetVisibility>().back().visible);
    CHECK_EQ(f.host.all<engine::SetVisibility>().size(), std::size_t{2});

    f.press("6");
    f.request();
    f.wait(1000);
    f.press("8");
    CHECK_EQ(f.host.all<engine::Accept>().back().transfer, "in-1");
    CHECK(f.host.all<engine::SetVisibility>().back().visible);
    f.result("in-1", engine::ResultCode::Done);
    CHECK(!f.host.all<engine::SetVisibility>().back().visible);
}

TEST(a_stray_enter_never_accepts) {
    Fixture f;
    f.ready();
    f.press("6");
    f.request();
    f.press(Key::Enter); // Already on its way when the request popped up.
    f.press("8");
    f.press(Key::Escape);
    CHECK(f.session->page() == Page::Request);
    CHECK(f.host.all<engine::Accept>().empty());
    f.wait(1000);
    f.press(Key::Enter);
    CHECK(f.host.all<engine::Accept>().empty());
    CHECK_EQ(f.host.all<engine::Decline>().size(), std::size_t{1});
    CHECK(f.session->page() == Page::Receive);
    f.result("in-1", engine::ResultCode::Declined);
    CHECK(f.session->page() == Page::Receive);
}

TEST(a_request_that_does_not_fit_can_only_be_declined) {
    Fixture f;
    f.ready();
    f.press("6");
    f.request(false);
    f.wait(1000);
    f.press("8");
    f.press(Key::Right);
    CHECK_EQ(f.session->button_focus(), std::size_t{0});
    CHECK_EQ(f.session->hints().slots[4].action, "");
    f.press(Key::Enter);
    CHECK(f.host.all<engine::Accept>().empty());
    CHECK_EQ(f.host.all<engine::Decline>().size(), std::size_t{1});
}

TEST(requests_outside_the_receive_screen_are_declined) {
    Fixture f;
    f.ready();
    f.request();
    CHECK(f.session->page() == Page::Home);
    CHECK_EQ(f.host.all<engine::Decline>().size(), std::size_t{1});
    f.press("6");
    f.request(true, "in-2");
    f.request(true, "in-3");
    CHECK_EQ(f.session->request().transfer, "in-2");
    CHECK_EQ(f.host.all<engine::Decline>().back().transfer, "in-3");
}

TEST(a_sender_that_gives_up_closes_the_request) {
    Fixture f;
    f.ready();
    f.press("6");
    f.request();
    f.result("in-1", engine::ResultCode::Cancelled);
    CHECK(f.session->page() == Page::Result);
    CHECK_EQ(f.session->outcome().title, "Cancelled");
}

TEST(received_text_and_files_are_shown_not_opened) {
    Fixture f;
    f.ready();
    f.press("6");
    f.request();
    f.wait(1000);
    f.press("8");
    engine::Result result;
    result.transfer = "in-1";
    result.direction = engine::Direction::Receive;
    result.code = engine::ResultCode::Done;
    result.paths = {f.folder.path() + "/Downloads/Hopstone/a\nb.txt"};
    f.session->handle_event(result);
    CHECK_EQ(f.session->outcome().title, "Saved 1 file");
    CHECK_EQ(f.session->outcome().folder, "~/Downloads/Hopstone");
    CHECK_EQ(f.session->outcome().files.front(), "a b.txt");
}

TEST(every_failure_has_words_and_a_sensible_next_step) {
    using engine::FailureReason;
    for (const auto reason : {FailureReason::Disconnected,
                              FailureReason::NeedsWifi,
                              FailureReason::NoSpace,
                              FailureReason::NotFound,
                              FailureReason::Busy,
                              FailureReason::Internal}) {
        Fixture f;
        f.ready();
        const auto id = f.sending();
        f.result(id, engine::ResultCode::Failed, reason);
        CHECK(f.session->page() == Page::Result);
        CHECK(!f.session->outcome().title.empty());
        CHECK(!f.session->outcome().detail.empty());
        CHECK(f.session->outcome().next == Outcome::Next::Retry);
        f.press("8");
        CHECK(f.session->page() == Page::Devices);
        CHECK_EQ(f.session->selection().count(), std::size_t{1});
        f.session->handle_event(engine::Device{"d9", "Pixel", engine::DeviceKind::Phone, engine::Via::Wifi});
        f.press("8");
        CHECK(f.host.all<engine::Send>().back().transfer != id);
    }
}

TEST(an_engine_crash_ends_the_transfer_and_waits_for_the_user) {
    Fixture f;
    f.ready();
    f.sending();
    f.session->engine_exited();
    CHECK(f.session->page() == Page::Result);
    CHECK_EQ(f.session->outcome().title, "Transfer engine stopped");
    CHECK_EQ(f.host.starts, 0);
    f.wait(60000);
    CHECK_EQ(f.host.starts, 0);
    f.press("8");
    CHECK_EQ(f.host.starts, 1);
    CHECK(f.session->page() == Page::Devices);
    const auto before = f.host.all<engine::Discover>().size();
    f.ready();
    CHECK_EQ(f.host.all<engine::Discover>().size(), before + 1);
    CHECK(f.host.all<engine::Discover>().back().on);
}

TEST(an_engine_crash_on_the_receive_screen_offers_a_restart) {
    Fixture f;
    f.ready();
    f.press("6");
    f.session->engine_exited();
    CHECK(f.session->page() == Page::EngineDown);
    f.press(Key::Enter);
    CHECK(f.session->page() == Page::Receive);
    f.ready();
    CHECK(f.host.all<engine::SetVisibility>().back().visible);
}

TEST(a_silent_engine_times_out) {
    Fixture f;
    f.wait(Session::kStartTimeoutMs - 1000);
    CHECK(f.session->engine_state() == EngineState::Starting);
    f.wait(2000);
    CHECK(f.session->engine_state() == EngineState::Down);
    CHECK_EQ(f.host.kills, 1);
    f.press("8");
    CHECK_EQ(f.host.starts, 1);
    CHECK(f.session->engine_state() == EngineState::Starting);
}

TEST(startup_errors_and_wrong_versions_are_explained) {
    Fixture f;
    f.session->handle_event(engine::Error{engine::ErrorCode::Startup, "No adapter"});
    f.session->engine_exited();
    CHECK_EQ(f.session->engine_message(), "Could not start: No adapter");

    Fixture other;
    other.session->handle_event(engine::Ready{2, "Cardputer", "/x"});
    CHECK(other.session->engine_state() == EngineState::Down);
    CHECK_EQ(other.host.kills, 1);
}

TEST(an_oversized_message_cannot_leave_a_transfer_hanging) {
    Fixture f;
    f.ready();
    f.session->handle_lost_message();
    CHECK(f.session->page() == Page::Home);
    f.sending();
    f.session->handle_lost_message();
    CHECK(f.session->page() == Page::Result);
    CHECK_EQ(f.host.all<engine::Cancel>().size(), std::size_t{1});
}

TEST(saved_settings_are_sent_once_after_ready) {
    Fixture f({"Zoë's Zero", "/data", false});
    f.ready();
    const auto sent = f.host.all<engine::Configure>();
    CHECK_EQ(sent.size(), std::size_t{1});
    CHECK_EQ(sent.front().name.value(), "Zoë's Zero");
    CHECK_EQ(sent.front().download_dir.value(), "/data");
    f.ready(); // The engine answers with its own spelling; that must not start a loop.
    CHECK_EQ(f.host.all<engine::Configure>().size(), std::size_t{1});
}

TEST(the_name_can_hold_the_navigation_keys) {
    Fixture f;
    f.ready();
    f.press("7");
    f.press(Key::Enter);
    CHECK(f.session->page() == Page::EditName);
    for (int i = 0; i < 40; ++i) {
        f.press(Key::Backspace);
    }
    f.press(Key::Enter);
    CHECK(f.session->page() == Page::EditName);
    CHECK(f.host.saved.empty());
    for (const char* key : {"4", "5", "8", "f", "x", " ", "z", "c", "ü"}) {
        f.press(key);
    }
    f.press(std::string("\x01", 1));
    f.press(Key::Enter);
    CHECK_EQ(f.host.saved.back().device_name, "458fx zcü");
    CHECK_EQ(f.host.all<engine::Configure>().back().name.value(), "458fx zcü");
    CHECK(!f.host.all<engine::Configure>().back().download_dir);
}

TEST(the_name_has_a_length_limit) {
    Fixture f;
    f.ready();
    f.press("7");
    f.press(Key::Enter);
    for (int i = 0; i < 100; ++i) {
        f.press("w");
    }
    CHECK_EQ(f.session->edit_text().size(), Session::kMaxNameBytes);
}

TEST(accented_letters_count_towards_what_phones_can_see) {
    Fixture f;
    f.ready();
    f.press("7");
    f.press(Key::Enter);
    for (int i = 0; i < 40; ++i) {
        f.press(Key::Backspace);
    }
    f.press("w");
    for (int i = 0; i < 40; ++i) {
        f.press("ü");
    }
    std::string expected = "w";
    for (int i = 0; i < 15; ++i) {
        expected += "ü";
    }
    CHECK_EQ(f.session->edit_text(), expected);
    f.press(Key::Enter);
    CHECK_EQ(f.session->device_name(), expected);
    CHECK_EQ(f.host.all<engine::Configure>().back().name.value(), expected);
}

TEST(a_saved_name_that_is_too_long_shows_as_phones_see_it) {
    Settings settings;
    for (int i = 0; i < 20; ++i) {
        settings.device_name += "ü";
    }
    Fixture f(settings);
    f.ready();
    CHECK_EQ(f.session->device_name(), settings.device_name.substr(0, 32));
    CHECK_EQ(f.host.all<engine::Configure>().back().name.value(), settings.device_name.substr(0, 32));
}

TEST(the_download_folder_can_be_chosen) {
    Fixture f;
    f.folder.folder("Photos");
    f.ready();
    f.press("7");
    f.press(Key::Down);
    f.press(Key::Enter);
    CHECK(f.session->page() == Page::Folder);
    CHECK_EQ(f.session->folder_browser().path(), f.folder.path());
    f.press(Key::Enter);
    f.press("8");
    CHECK(f.session->page() == Page::Settings);
    CHECK_EQ(f.host.saved.back().download_dir, f.folder.path() + "/Photos");
    CHECK_EQ(f.host.all<engine::Configure>().back().download_dir.value(), f.folder.path() + "/Photos");
}

TEST(all_and_none_work_on_the_open_folder) {
    Fixture f;
    f.folder.file("sub/c.txt", 7);
    f.press("5");
    f.press("6");
    CHECK_EQ(f.session->selection().count(), std::size_t{2});
    CHECK_EQ(f.session->selection().bytes(), 100U + 2U * 1024U * 1024U);
    CHECK_EQ(f.session->hints().slots[2].action, "None");
    f.press("6");
    CHECK(f.session->selection().empty());
    f.press("8");
    CHECK(f.session->page() == Page::Files);
    CHECK(f.session->take_notice().has_value());
}

TEST(names_that_json_cannot_carry_are_refused) {
    Fixture f;
    f.folder.file("0\xFF.txt", 1);
    f.press("5");
    f.press(Key::Enter);
    CHECK(f.session->selection().empty());
    CHECK(f.session->take_notice().has_value());
}

TEST(held_keys_repeat_only_movement_and_typing) {
    Fixture f;
    f.ready();
    CHECK(f.session->handle_key({Key::Text, "x"}, true));
    CHECK_EQ(f.session->home_cursor(), std::size_t{1});
    CHECK(!f.session->handle_key({Key::Text, "7"}, true));
    CHECK(!f.session->handle_key({Key::Enter, {}}, true));
    CHECK(f.session->page() == Page::Home);
}

TEST(names_from_phones_are_cleaned) {
    Fixture f;
    f.ready();
    f.to_devices();
    f.session->handle_event(
        engine::Device{"d2", "\u202Eevil\n\x1b[0m", engine::DeviceKind::Phone, engine::Via::Wifi});
    f.session->handle_event(engine::Device{"d3", "\n\t", engine::DeviceKind::Phone, engine::Via::Wifi});
    CHECK_EQ(f.session->devices().at(1).name, "evil [0m");
    CHECK_EQ(f.session->devices().at(2).name, "Unnamed device");
}

TEST(every_shown_hint_does_something) {
    using Step = void (*)(Fixture&);
    const std::vector<std::pair<Page, Step>> pages = {
        {Page::Files,
         [](Fixture& f) {
             f.press("5");
             f.press(Key::Enter);
         }},
        {Page::Devices, [](Fixture& f) { f.to_devices(); }},
        {Page::WifiWarning,
         [](Fixture& f) {
             f.ready(false);
             f.to_devices();
             f.press("8");
         }},
        {Page::Transfer, [](Fixture& f) { f.sending(); }},
        {Page::Receive, [](Fixture& f) { f.press("6"); }},
        {Page::Request,
         [](Fixture& f) {
             f.press("6");
             f.request();
             f.wait(1000);
         }},
        {Page::Result, [](Fixture& f) { f.result(f.sending(), engine::ResultCode::Declined); }},
        {Page::Settings, [](Fixture& f) { f.press("7"); }},
        {Page::Folder,
         [](Fixture& f) {
             f.press("7");
             f.press(Key::Down);
             f.press("8");
         }},
        {Page::EngineDown,
         [](Fixture& f) {
             f.press("6");
             f.session->engine_exited();
         }},
    };
    for (const auto& [page, open] : pages) {
        for (std::size_t slot = 0; slot < 5; ++slot) {
            Fixture f;
            f.ready();
            open(f);
            CHECK(f.session->page() == page);
            const auto hint = f.session->hints().slots[slot];
            CHECK_EQ(hint.key.empty(), hint.action.empty());
            CHECK(slot != 0 || !hint.action.empty());
            if (!hint.action.empty()) {
                CHECK(f.session->handle_key({Key::Text, std::to_string(slot + 4)}));
            }
        }
    }
}
