/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "app_viewmodel.h"

#include "logger.h"
#include "text.h"

#include <utility>

#include <unistd.h>

namespace viewmodel {
namespace {

std::string unpack_character(uint32_t key) {
    std::string text;
    for (; key != 0; key >>= 8U) {
        text += static_cast<char>(key & 0xFFU);
    }
    return text;
}

std::optional<model::KeyPress> to_key_press(uint32_t key) {
    switch (key) {
    case LV_KEY_UP:
        return model::KeyPress{model::Key::Up, {}};
    case LV_KEY_DOWN:
        return model::KeyPress{model::Key::Down, {}};
    case LV_KEY_LEFT:
        return model::KeyPress{model::Key::Left, {}};
    case LV_KEY_RIGHT:
        return model::KeyPress{model::Key::Right, {}};
    case LV_KEY_ENTER:
        return model::KeyPress{model::Key::Enter, {}};
    case LV_KEY_ESC:
        return model::KeyPress{model::Key::Escape, {}};
    case LV_KEY_BACKSPACE:
    case LV_KEY_DEL:
        return model::KeyPress{model::Key::Backspace, {}};
    case LV_KEY_HOME:
        return model::KeyPress{model::Key::Home, {}};
    case LV_KEY_END:
        return model::KeyPress{model::Key::End, {}};
    case LV_KEY_PREV:
        return model::KeyPress{model::Key::PageUp, {}};
    case LV_KEY_NEXT:
        return model::KeyPress{model::Key::PageDown, {}};
    default:
        break;
    }
    auto text = unpack_character(key);
    if (key < 0x20 || !model::text::valid_utf8(text)) {
        return std::nullopt;
    }
    return model::KeyPress{model::Key::Text, std::move(text)};
}

} // namespace

AppViewModel::AppViewModel(AppOptions options)
    : options_(std::move(options)), session_(*this, options_.home, options_.settings),
      title_subject_(session_.title().c_str()), dark_mode_subject_(session_.settings().dark_mode),
      current_page_subject_(static_cast<int>(session_.page())), revision_subject_(0),
      quit_requested_subject_(false) {
}

lv_subject_t* AppViewModel::title_subject() {
    return title_subject_.native();
}

lv_subject_t* AppViewModel::dark_mode_subject() {
    return dark_mode_subject_.native();
}

lv_subject_t* AppViewModel::current_page_subject() {
    return current_page_subject_.native();
}

lv_subject_t* AppViewModel::revision_subject() {
    return revision_subject_.native();
}

lv_subject_t* AppViewModel::quit_requested_subject() {
    return quit_requested_subject_.native();
}

const model::Session& AppViewModel::session() const {
    return session_;
}

const std::string& AppViewModel::log_path() const {
    return options_.log_path;
}

bool AppViewModel::is_dark_mode() const {
    return session_.settings().dark_mode;
}

model::Page AppViewModel::current_page() const {
    return session_.page();
}

std::optional<model::Notice> AppViewModel::take_notice() {
    return session_.take_notice();
}

void AppViewModel::limit_scroll(std::size_t last) {
    session_.limit_scroll(last);
}

void AppViewModel::start() {
    session_.engine_starting();
    launch();
    publish();
}

void AppViewModel::poll(uint64_t now_ms) {
    session_.tick(now_ms);
    const auto output = process_.poll();
    for (const auto& line : output.lines) {
        // Lines of an engine that is being replaced say nothing about the new one.
        if (restart_pending_) {
            break;
        }
        const auto result = engine::parse_event(line);
        if (result.event) {
            session_.handle_event(*result.event);
        }
        else {
            LOG_WARN("engine message ignored: {}", result.ignored);
        }
    }
    if (output.dropped_lines > 0) {
        LOG_WARN("engine sent {} oversized messages", output.dropped_lines);
        session_.handle_lost_message();
    }
    if (output.exited) {
        LOG_WARN("engine exited with {}", output.exit_status);
        if (std::exchange(restart_pending_, false)) {
            launch();
        }
        else {
            session_.engine_exited();
        }
    }
    publish();
}

bool AppViewModel::handle_key(uint32_t key, bool repeat) {
    const auto press = to_key_press(key);
    const bool handled = press && session_.handle_key(*press, repeat);
    publish();
    return handled;
}

void AppViewModel::request_quit() {
    quit_requested_subject_.set(true);
}

bool AppViewModel::shut_down(uint64_t now_ms) {
    return process_.stop(now_ms);
}

void AppViewModel::send_command(const engine::Command& command) {
    process_.send(engine::encode_command(command));
}

void AppViewModel::start_engine() {
    if (process_.running()) {
        restart_pending_ = true;
        process_.kill_now();
        return;
    }
    launch();
}

void AppViewModel::kill_engine() {
    process_.kill_now();
}

void AppViewModel::save_settings(const model::Settings& settings) {
    if (options_.save_settings) {
        options_.save_settings(settings);
    }
}

void AppViewModel::launch() {
    if (::access(options_.engine_path.c_str(), X_OK) != 0) {
        LOG_ERROR("engine not found: {}", options_.engine_path);
        session_.engine_failed("The transfer engine is missing. Reinstall the app.");
        return;
    }
    std::string error;
    if (process_.start(options_.engine_path, options_.log_path, error)) {
        LOG_INFO("engine started: {}", options_.engine_path);
        return;
    }
    LOG_ERROR("engine {} could not start: {}", options_.engine_path, error);
    session_.engine_failed("The transfer engine could not start: " + model::text::sanitize(error) + ".");
}

void AppViewModel::publish() {
    if (!session_.take_changed()) {
        return;
    }
    title_subject_.set(session_.title().c_str());
    if (dark_mode_subject_.value() != session_.settings().dark_mode) {
        dark_mode_subject_.set(session_.settings().dark_mode);
    }
    if (current_page_subject_.value() != static_cast<int>(session_.page())) {
        current_page_subject_.set(static_cast<int>(session_.page()));
    }
    revision_subject_.set(revision_subject_.value() + 1);
}

} // namespace viewmodel
