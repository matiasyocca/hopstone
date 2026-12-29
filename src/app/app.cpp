/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "app.h"

#include "application_config.h"
#include "asset_manager.h"
#include "earlier_names.h"
#include "engine_process.h"
#include "help_popup.h"
#include "logger.h"
#include "linux_input.h"
#include "screenshot_service.h"
#include "screen_manager.h"
#include "app_viewmodel.h"
#include "theme.h"
#include "toast.h"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#if USE_DESKTOP
#include "desktop_simulator_frame.h"
#endif

#if !USE_DESKTOP
#if APP_USE_DRM
#include "src/drivers/display/drm/lv_linux_drm.h"
#else
#include "src/drivers/display/fb/lv_linux_fbdev.h"
#endif
#endif

#ifndef APP_FRAMEBUFFER_DEVICE
#define APP_FRAMEBUFFER_DEVICE "/dev/fb0"
#endif

#ifndef APP_DRM_DEVICE
#define APP_DRM_DEVICE "/dev/dri/card0"
#endif

#ifndef APP_DRM_CONNECTOR_ID
#define APP_DRM_CONNECTOR_ID -1
#endif

#ifndef APP_CONFIG_FILE
#define APP_CONFIG_FILE "hopstone.conf"
#endif

namespace app {
namespace {

void quit_requested_observer(lv_observer_t* observer, lv_subject_t* subject) {
    auto* running = static_cast<bool*>(lv_observer_get_user_data(observer));
    if (running && lv_subject_get_int(subject)) {
        *running = false;
    }
}

constexpr uint64_t kEnginePollMs = 20;

volatile std::sig_atomic_t stop_signal = 0;

// APPLaunch ends an app with SIGTERM when ESC is held for three seconds.
void install_signal_handlers() {
    struct sigaction action {};
    action.sa_handler = [](int) { stop_signal = 1; };
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, nullptr);
    sigaction(SIGINT, &action, nullptr);
    std::signal(SIGPIPE, SIG_IGN);
}

uint64_t monotonic_ms() {
    static const auto start = std::chrono::steady_clock::now();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
}

std::string home_directory() {
    const char* home = std::getenv("HOME");
    return home && home[0] == '/' ? home : "/";
}

std::string writable_config_path() {
    if (const char* xdg_config_home = std::getenv("XDG_CONFIG_HOME")) {
        const std::filesystem::path root(xdg_config_home);
        if (!root.empty() && root.is_absolute()) {
            return (root / "hopstone" / "hopstone.conf").string();
        }
    }
    if (const char* home = std::getenv("HOME")) {
        const std::filesystem::path root(home);
        if (!root.empty() && root.is_absolute()) {
            return (root / ".config" / "hopstone" / "hopstone.conf").string();
        }
    }
    return APP_CONFIG_FILE;
}

model::Settings load_settings(const std::string& user_config_path) {
    std::string path = APP_CONFIG_FILE;
    std::error_code filesystem_error;
    if (std::filesystem::is_regular_file(user_config_path, filesystem_error)) {
        path = user_config_path;
    }

    ApplicationConfig config;
    std::string error;
    if (load_application_config(path, config, error)) {
        LOG_INFO("loaded config: {}", path);
    }
    else {
        LOG_WARN("failed to load config {}: {}; using defaults", path, error);
    }
    return {config.device_name, config.download_dir, config.dark_mode};
}

void save_settings(const std::string& path, const model::Settings& settings) {
    ApplicationConfig config;
    config.dark_mode = settings.dark_mode;
    config.device_name = settings.device_name;
    config.download_dir = settings.download_dir;
    std::string error;
    if (save_application_config(path, config, error)) {
        LOG_INFO("saved config: {}", path);
    }
    else {
        LOG_WARN("failed to save config {}: {}", path, error);
    }
}

view::widgets::ToastTone toast_tone(model::Tone tone) {
    switch (tone) {
        case model::Tone::Success:
            return view::widgets::ToastTone::Success;
        case model::Tone::Warning:
            return view::widgets::ToastTone::Warning;
        case model::Tone::Error:
            return view::widgets::ToastTone::Error;
        case model::Tone::Info:
            break;
    }
    return view::widgets::ToastTone::Default;
}

class ShortcutController {
public:
    ShortcutController(viewmodel::AppViewModel& view_model, AssetManager& assets)
        : view_model_(view_model),
          toast_(std::make_unique<view::widgets::Toast>(lv_layer_top(), view_model, assets)),
          help_popup_(std::make_unique<view::widgets::HelpPopup>(lv_layer_top(), view_model, assets)) {
        toast_->build();
        help_popup_->build();
        platform::set_key_listener(key_listener, this);
    }

    ~ShortcutController() {
        platform::clear_key_listener(key_listener, this);
    }

    void show_notice() {
        if (const auto notice = view_model_.take_notice()) {
            toast_->show(notice->message, toast_tone(notice->tone));
        }
        // A request can arrive at any time and must not hide behind the help.
        if (help_popup_->visible() && help_page_ != view_model_.current_page()) {
            help_popup_->hide();
        }
    }

    void show_closing() {
        platform::clear_key_listener(key_listener, this);
        help_popup_->hide();
        toast_->show_persistent("Closing...");
    }

private:
    void handle_key(uint32_t key, platform::KeyAction action) {
        using platform::KeyAction;
        if (key == platform::kKeyPrintScreen) {
            if (action == KeyAction::Press) {
                save_screenshot();
            }
            return;
        }
        if (key == platform::kKeyHelp) {
            if (action == KeyAction::Press) {
                toggle_help();
            }
            return;
        }
        if (help_popup_->visible()) {
            if (key == LV_KEY_ESC && action == KeyAction::Press) {
                help_popup_->hide();
            }
            return;
        }

        const bool exit_key = key == LV_KEY_ESC || key == '4';
        switch (action) {
            case KeyAction::Press:
                if (exit_key && view_model_.current_page() == model::Page::Home) {
                    exit_armed_ = true;
                    toast_->show_persistent_highlighted(
                        "Hold ", "ESC", " to exit", view::widgets::ToastTone::Warning);
                    return;
                }
                toast_->hide();
                view_model_.handle_key(key, false);
                return;
            case KeyAction::Repeat:
                if (!exit_armed_) {
                    view_model_.handle_key(key, true);
                }
                return;
            case KeyAction::Hold:
                if (exit_key && exit_armed_) {
                    view_model_.request_quit();
                }
                return;
            case KeyAction::Release:
                if (std::exchange(exit_armed_, false)) {
                    toast_->hide();
                }
                return;
        }
    }

    void save_screenshot() {
        const auto result = platform::screenshot::capture_active_screen();
        if (result.success) {
            LOG_INFO("screenshot saved: {}", result.path);
            toast_->show_highlighted(
                "Saved to ", result.path, "", view::widgets::ToastTone::Success, 5200, true);
        }
        else {
            LOG_WARN("screenshot failed: {}", result.error);
            toast_->show("Screenshot failed: " + result.error, view::widgets::ToastTone::Error, 3200);
        }
    }

    void toggle_help() {
        toast_->hide();
        if (help_popup_->visible()) {
            help_popup_->hide();
            return;
        }
        help_page_ = view_model_.current_page();
        help_popup_->show(help_page_);
    }

    static void key_listener(uint32_t key, platform::KeyAction action, void* user_data) {
        auto* controller = static_cast<ShortcutController*>(user_data);
        if (controller) {
            controller->handle_key(key, action);
        }
    }

    viewmodel::AppViewModel& view_model_;
    std::unique_ptr<view::widgets::Toast> toast_;
    std::unique_ptr<view::widgets::HelpPopup> help_popup_;
    model::Page help_page_{model::Page::Home};
    bool exit_armed_{false};
};

#if !USE_DESKTOP
lv_display_t* init_device_display() {
#if APP_USE_DRM
    auto* display = lv_linux_drm_create();
    if (!display) {
        return nullptr;
    }

    if (lv_linux_drm_set_file(display, APP_DRM_DEVICE, APP_DRM_CONNECTOR_ID) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }

    platform::init_key_input(display);
    return display;
#else
    auto* display = lv_linux_fbdev_create();
    if (!display) {
        return nullptr;
    }

    if (lv_linux_fbdev_set_file(display, APP_FRAMEBUFFER_DEVICE) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }

    platform::init_key_input(display);
    return display;
#endif
}
#endif

} // namespace

int Application::run() {
    install_signal_handlers();
    logger::Logger::init();
    logger::Logger::set_tag("hopstone");

    lv_init();

    // LVGL 9.5's lv_delay_ms() busy-waits unless a delay callback is
    // registered. The fbdev/DRM drivers only set the tick callback, so install
    // a real sleep here; the desktop simulator replaces it with SDL_Delay.
    lv_delay_set_cb([](uint32_t ms) {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    });

    AssetManager assets;
    for (const auto& root : assets.roots()) {
        LOG_INFO("asset root: {}", root.string());
    }

    const std::string user_config_path = writable_config_path();
    viewmodel::AppOptions options;
    options.home = home_directory();
    options.engine_path = engine::find_engine();
    options.log_path = engine::default_log_path();
    carry_over_settings(user_config_path);
    carry_over_log(options.log_path);
    options.settings = load_settings(user_config_path);
    options.save_settings = [user_config_path](const model::Settings& settings) {
        save_settings(user_config_path, settings);
    };
    viewmodel::AppViewModel view_model(std::move(options));

#if USE_DESKTOP
    DesktopSimulatorFrame simulator_frame(assets);
    auto* display = simulator_frame.display();
#else
    auto* display = init_device_display();
#endif
    if (!display) {
        LOG_ERROR("failed to initialize display");
        return 1;
    }

    auto* standard_font = assets.load_standard_font(14);
    view::apply_lvgl_theme(display, view_model.is_dark_mode(), standard_font);

#if USE_DESKTOP
    simulator_frame.bind_dark_mode(view_model.dark_mode_subject());
#endif

    ScreenManager screen_manager(view_model, assets);
    screen_manager.start();
    ShortcutController shortcuts(view_model, assets);

    bool running = true;
    auto* quit_observer = lv_subject_add_observer(view_model.quit_requested_subject(),
                                                  quit_requested_observer,
                                                  &running);

    LOG_INFO("LVGL app started at {}x{}", lv_display_get_horizontal_resolution(display),
             lv_display_get_vertical_resolution(display));
    view_model.start();
    uint64_t next_poll = 0;
    while (running && !stop_signal
#if USE_DESKTOP
           && simulator_frame.process_events()
#endif
    ) {
        if (const auto now = monotonic_ms(); now >= next_poll) {
            next_poll = now + kEnginePollMs;
            view_model.poll(now);
        }
        shortcuts.show_notice();
        // Sleep until the next LVGL timer is due, clamped to 1..5 ms so input
        // latency stays the same while an idle loop no longer spins a core.
        uint32_t time_until_next = lv_timer_handler();
        if (time_until_next == LV_NO_TIMER_READY) {
            time_until_next = 5;
        }
        lv_delay_ms(std::clamp<uint32_t>(time_until_next, 1, 5));
    }

    if (quit_observer) {
        lv_observer_remove(quit_observer);
    }

    // The engine may need a moment to give Wi-Fi back, so keep drawing meanwhile.
    shortcuts.show_closing();
    while (!view_model.shut_down(monotonic_ms())) {
        lv_timer_handler();
        lv_delay_ms(5);
    }

    return 0;
}

} // namespace app
