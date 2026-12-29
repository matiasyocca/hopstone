/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include "file_browser.h"
#include "file_selection.h"
#include "protocol.h"
#include "transfer_rate.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace model {

enum class Page {
    Home,
    Files,
    Devices,
    WifiWarning,
    Transfer,
    Receive,
    Request,
    Result,
    Settings,
    EditName,
    Folder,
    EngineDown,
};

enum class EngineState {
    Starting,
    Ready,
    Down,
};

enum class Key {
    Text,
    Up,
    Down,
    Left,
    Right,
    Enter,
    Escape,
    Backspace,
    Home,
    End,
    PageUp,
    PageDown,
};

struct KeyPress {
    Key key{Key::Text};
    std::string text;
};

struct Settings {
    // Empty means "whatever the engine uses by default".
    std::string device_name;
    std::string download_dir;
    bool dark_mode{false};
};

// What the session asks the rest of the program to do.
class SessionHost {
public:
    virtual ~SessionHost() = default;
    virtual void send_command(const engine::Command& command) = 0;
    virtual void start_engine() = 0;
    virtual void kill_engine() = 0;
    virtual void save_settings(const Settings& settings) = 0;
};

struct NavHint {
    std::string key;
    std::string action;
};

// The five slots sit above the keys 4 to 8. An empty action means the key does nothing.
struct NavHints {
    bool typing{false};
    std::array<NavHint, 5> slots;
};

enum class Tone {
    Info,
    Success,
    Warning,
    Error,
};

struct Notice {
    std::string message;
    Tone tone{Tone::Info};
};

struct NearbyDevice {
    std::string id;
    std::string name;
    engine::DeviceKind kind{engine::DeviceKind::Unknown};
    engine::Via via{engine::Via::Wifi};
};

struct IncomingRequest {
    std::string transfer;
    std::string from;
    std::string pin;
    std::string preview;
    std::vector<std::string> files;
    engine::PayloadKind kind{engine::PayloadKind::Files};
    uint64_t bytes{0};
    uint64_t free_bytes{0};
    bool fits{false};
};

struct Transfer {
    enum class Phase {
        Connecting,
        Waiting,
        Active,
        Cancelling,
    };

    std::string id;
    std::string peer;
    std::string pin;
    engine::Direction direction{engine::Direction::Send};
    Phase phase{Phase::Connecting};
    std::size_t files{0};
    uint64_t done{0};
    uint64_t total{0};
    uint64_t cancel_sent_ms{0};
    uint64_t stop_armed_until_ms{0};
    TransferRate rate;

    int percent() const;
};

struct Outcome {
    enum class Next {
        None,
        Retry,
        ReceiveMore,
        Restart,
    };

    engine::Direction direction{engine::Direction::Send};
    Tone tone{Tone::Info};
    std::string title;
    std::string detail;
    std::string folder;
    std::vector<std::string> files;
    std::optional<std::string> text;
    Next next{Next::None};
};

// All state and rules of the app, without LVGL, processes or clocks.
class Session {
public:
    static constexpr int kPageRows = 5;
    // In UTF-8 bytes, the engine's own limit, so phones see the whole name.
    static constexpr std::size_t kMaxNameBytes = 32;
    static constexpr uint64_t kStartTimeoutMs = 20000;
    static constexpr uint64_t kCancelTimeoutMs = 10000;
    static constexpr uint64_t kRequestGuardMs = 700;
    static constexpr uint64_t kBluetoothOnlyBytes = 1024U * 1024U;

    Session(SessionHost& host, std::string home, Settings settings);

    void engine_starting();
    void engine_failed(const std::string& message);
    void engine_exited();
    void handle_event(const engine::Event& event);
    // The engine sent something too long to read. If that was a result, nothing else would end the transfer.
    void handle_lost_message();
    // Returns false when the key means nothing on this page. Repeats of a held key only move or type.
    bool handle_key(const KeyPress& press, bool repeat = false);
    void tick(uint64_t now_ms);
    // The views know how much fits on the screen.
    void limit_scroll(std::size_t last);

    // True once after any change that needs a redraw.
    bool take_changed();
    std::optional<Notice> take_notice();

    Page page() const;
    std::string title() const;
    NavHints hints() const;
    EngineState engine_state() const;
    const std::string& engine_message() const;
    const engine::Network& network() const;
    const std::string& home() const;
    const Settings& settings() const;
    std::string device_name() const;
    std::string download_dir() const;
    uint64_t now() const;

    std::size_t home_cursor() const;
    std::size_t settings_cursor() const;
    std::size_t button_focus() const;
    std::size_t scroll() const;
    const std::string& edit_text() const;
    const FileBrowser& browser() const;
    const FileBrowser& folder_browser() const;
    const FileSelection& selection() const;
    const std::vector<NearbyDevice>& devices() const;
    std::size_t device_cursor() const;
    const NearbyDevice* chosen_device() const;
    const IncomingRequest& request() const;
    const Transfer& transfer() const;
    const Outcome& outcome() const;
    bool stop_armed() const;

private:
    void on(const engine::Ready& event);
    void on(const engine::Network& event);
    void on(const engine::Device& event);
    void on(const engine::Gone& event);
    void on(const engine::Waiting& event);
    void on(const engine::Request& event);
    void on(const engine::Progress& event);
    void on(const engine::Result& event);
    void on(const engine::Error& event);

    bool key_home(Key key, int nav);
    bool key_files(Key key, int nav, const std::string& text);
    bool key_devices(Key key, int nav);
    bool key_wifi_warning(Key key, int nav);
    bool key_transfer(Key key);
    bool key_request(Key key, int nav);
    bool key_result(Key key, int nav);
    bool key_settings(Key key, int nav);
    bool key_edit(const KeyPress& press);
    bool key_folder(Key key, int nav);
    bool key_engine_down(Key key, int nav);
    static bool move_browser(FileBrowser& browser, Key key);
    bool move_button(Key key);

    void show(Page page);
    void sync_engine();
    void open_files();
    void open_devices();
    void open_receive();
    void restart_engine();
    void engine_down(const std::string& message);
    void toggle_file(const FileEntry& entry);
    void toggle_all();
    bool folder_has_unselected() const;
    void choose_device();
    void send_to(const NearbyDevice& device);
    void accept();
    void decline();
    void press_cancel();
    void finish(const engine::Result& result, const std::string& peer);
    void set_folder(const std::string& path);
    void apply_settings();
    void notify(std::string message, Tone tone = Tone::Info);
    const NearbyDevice* find_device(const std::string& id) const;

    SessionHost& host_;
    std::string home_;
    Settings settings_;
    uint64_t now_ms_{0};
    bool changed_{true};
    std::optional<Notice> notice_;

    Page page_{Page::Home};
    std::size_t home_cursor_{0};
    std::size_t settings_cursor_{0};
    std::size_t button_focus_{0};
    std::size_t scroll_{0};
    std::string edit_text_;
    uint64_t guard_until_ms_{0};
    uint64_t last_refresh_ms_{0};

    EngineState engine_state_{EngineState::Starting};
    std::string engine_message_;
    uint64_t engine_started_ms_{0};
    bool configured_{false};
    bool discovering_{false};
    bool visible_{false};
    std::string engine_name_;
    std::string engine_download_dir_;
    engine::Network network_;
    Page resume_page_{Page::Home};

    FileBrowser browser_{FileBrowser::Show::FilesAndFolders};
    FileBrowser folder_browser_{FileBrowser::Show::FoldersOnly};
    FileSelection selection_;
    std::vector<NearbyDevice> devices_;
    std::string focused_device_;
    IncomingRequest request_;
    std::optional<Transfer> transfer_;
    Outcome outcome_;
    uint64_t next_transfer_{1};
};

} // namespace model
