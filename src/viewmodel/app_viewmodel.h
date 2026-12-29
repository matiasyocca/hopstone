/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include "engine_process.h"
#include "session.h"
#include "subjects.h"

#include "lvgl.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace viewmodel {

struct AppOptions {
    std::string home;
    std::string engine_path;
    std::string log_path;
    model::Settings settings;
    std::function<void(const model::Settings&)> save_settings;
};

// Connects the session to the engine process and publishes changes to the views.
class AppViewModel final : private model::SessionHost {
public:
    explicit AppViewModel(AppOptions options);

    AppViewModel(const AppViewModel&) = delete;
    AppViewModel& operator=(const AppViewModel&) = delete;

    lv_subject_t* title_subject();
    lv_subject_t* dark_mode_subject();
    lv_subject_t* current_page_subject();
    // Changes whenever anything on the screen may have changed.
    lv_subject_t* revision_subject();
    lv_subject_t* quit_requested_subject();

    const model::Session& session() const;
    const std::string& log_path() const;
    bool is_dark_mode() const;
    model::Page current_page() const;
    std::optional<model::Notice> take_notice();
    void limit_scroll(std::size_t last);

    void start();
    void poll(uint64_t now_ms);
    // key is an LV_KEY_* value or a UTF-8 character packed as the LVGL keypad drivers do.
    bool handle_key(uint32_t key, bool repeat);
    void request_quit();
    // Call until it returns true, after the main loop has ended.
    bool shut_down(uint64_t now_ms);

private:
    void send_command(const engine::Command& command) override;
    void start_engine() override;
    void kill_engine() override;
    void save_settings(const model::Settings& settings) override;

    void launch();
    void publish();

    AppOptions options_;
    model::Session session_;
    engine::EngineProcess process_;
    bool restart_pending_{false};

    reactive::StringSubject<512> title_subject_;
    reactive::BoolSubject dark_mode_subject_;
    reactive::IntSubject current_page_subject_;
    reactive::IntSubject revision_subject_;
    reactive::BoolSubject quit_requested_subject_;
};

} // namespace viewmodel
