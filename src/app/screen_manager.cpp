/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "screen_manager.h"

#include "menu_screens.h"
#include "send_screens.h"
#include "transfer_screens.h"

namespace app {
namespace {

void flush_page_switch_async(void* user_data) {
    auto* manager = static_cast<ScreenManager*>(user_data);
    if (manager) {
        manager->flush_page_switch();
    }
}

void current_page_observer(lv_observer_t* observer, lv_subject_t*) {
    auto* manager = static_cast<ScreenManager*>(lv_observer_get_target(observer));
    if (manager) {
        manager->request_page_switch();
    }
}

} // namespace

ScreenManager::ScreenManager(viewmodel::AppViewModel& view_model, AssetManager& assets)
    : view_model_(view_model), assets_(assets) {}

ScreenManager::~ScreenManager() {
    lv_async_call_cancel(flush_page_switch_async, this);

    if (page_observer_) {
        lv_observer_remove(page_observer_);
        page_observer_ = nullptr;
    }
}

void ScreenManager::start() {
    if (page_observer_) {
        return;
    }

    page_observer_ = lv_subject_add_observer_with_target(view_model_.current_page_subject(),
                                                         current_page_observer,
                                                         this,
                                                         nullptr);
}

void ScreenManager::request_page_switch() {
    if (page_switch_scheduled_) {
        return;
    }

    page_switch_scheduled_ = lv_async_call(flush_page_switch_async, this) == LV_RESULT_OK;
}

void ScreenManager::flush_page_switch() {
    page_switch_scheduled_ = false;

    const auto page = view_model_.current_page();
    if (loaded_page_ == page) {
        return;
    }

    auto next_screen = make_screen(page);
    next_screen->init();
    lv_screen_load(next_screen->root());
    current_screen_ = std::move(next_screen);
    loaded_page_ = page;
}

std::unique_ptr<screen::BaseScreen> ScreenManager::make_screen(model::Page page) {
    switch (page) {
        case model::Page::Home:
            break;
        case model::Page::Files:
        case model::Page::Folder:
            return std::make_unique<screen::FilesScreen>(view_model_, assets_);
        case model::Page::Devices:
            return std::make_unique<screen::DevicesScreen>(view_model_, assets_);
        case model::Page::WifiWarning:
            return std::make_unique<screen::WifiWarningScreen>(view_model_, assets_);
        case model::Page::Transfer:
            return std::make_unique<screen::TransferScreen>(view_model_, assets_);
        case model::Page::Receive:
            return std::make_unique<screen::ReceiveScreen>(view_model_, assets_);
        case model::Page::Request:
            return std::make_unique<screen::RequestScreen>(view_model_, assets_);
        case model::Page::Result:
            return std::make_unique<screen::ResultScreen>(view_model_, assets_);
        case model::Page::Settings:
            return std::make_unique<screen::SettingsScreen>(view_model_, assets_);
        case model::Page::EditName:
            return std::make_unique<screen::EditNameScreen>(view_model_, assets_);
        case model::Page::EngineDown:
            return std::make_unique<screen::EngineDownScreen>(view_model_, assets_);
    }
    return std::make_unique<screen::HomeScreen>(view_model_, assets_);
}

} // namespace app
