#pragma once

#include "lvgl.h"

#include <cstdint>

namespace platform {

constexpr uint32_t kSpecialKeyBase = 0x200000U;
constexpr uint32_t kKeyPrintScreen = kSpecialKeyBase | 18U;
constexpr uint32_t kKeyHelp = kSpecialKeyBase | 19U;

enum class KeyAction {
    Press,
    Hold,
    Repeat,
    Release,
};

using KeyListener = void (*)(uint32_t key, KeyAction action, void* user_data);

void init_key_input(lv_display_t* display);
void attach_key_router(lv_indev_t* indev);
void set_key_listener(KeyListener listener, void* user_data);
void clear_key_listener(KeyListener listener, void* user_data);

} // namespace platform
