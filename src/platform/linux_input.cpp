#include "linux_input.h"

#include <cstdint>

#if !USE_DESKTOP
#include "evdev_keymap.h"

#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <string>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

#ifndef APP_KEY_INPUT_DEVICE
#define APP_KEY_INPUT_DEVICE ""
#endif

namespace platform {
namespace {

constexpr uint32_t kHoldMs = 700;
constexpr uint32_t kRepeatDelayMs = 500;
constexpr uint32_t kRepeatIntervalMs = 90;

KeyListener key_listener = nullptr;
void* key_listener_user_data = nullptr;
uint32_t pressed_key = 0;
uint32_t press_started_at = 0;
uint32_t last_repeat_at = 0;
bool hold_sent = false;
lv_timer_t* held_key_timer = nullptr;

#if !USE_DESKTOP
struct EvdevKeypad {
    EvdevKeypad(int descriptor, bool built_in) : fd(descriptor), keymap(built_in) {
    }

    int fd;
    EvdevKeymap keymap;
    lv_indev_state_t state{LV_INDEV_STATE_RELEASED};
    uint32_t key{0};
    bool router_event_pending{false};
    uint32_t router_key{0};
    bool router_pressed{false};
};
#endif

void emit(uint32_t key, KeyAction action) {
    if (key_listener) {
        key_listener(key, action, key_listener_user_data);
    }
}

void held_key_timer_cb(lv_timer_t*) {
    if (!pressed_key) {
        return;
    }
    const uint32_t held_ms = lv_tick_elaps(press_started_at);
    if (!hold_sent && held_ms >= kHoldMs) {
        hold_sent = true;
        emit(pressed_key, KeyAction::Hold);
    }
    if (pressed_key && held_ms >= kRepeatDelayMs && lv_tick_elaps(last_repeat_at) >= kRepeatIntervalMs) {
        last_repeat_at = lv_tick_get();
        emit(pressed_key, KeyAction::Repeat);
    }
}

void route_key_state(uint32_t key, bool pressed) {
    if (pressed && pressed_key != key) {
        pressed_key = key;
        press_started_at = lv_tick_get();
        last_repeat_at = press_started_at;
        hold_sent = false;
        if (!held_key_timer) {
            held_key_timer = lv_timer_create(held_key_timer_cb, 30, nullptr);
        }
        lv_timer_resume(held_key_timer);
        emit(key, KeyAction::Press);
    }
    else if (!pressed && pressed_key == key) {
        pressed_key = 0;
        lv_timer_pause(held_key_timer);
        emit(key, KeyAction::Release);
    }
}

void key_event_cb(lv_event_t* event) {
    LV_UNUSED(event);

    auto* indev = lv_indev_active();
    if (!indev) {
        return;
    }

#if !USE_DESKTOP
    auto* keypad = static_cast<EvdevKeypad*>(lv_indev_get_driver_data(indev));
    if (keypad) {
        // LVGL emits LV_EVENT_KEY on every poll, even when evdev had no new event.
        if (!keypad->router_event_pending) {
            return;
        }

        keypad->router_event_pending = false;
        const auto key = keypad->router_key;
        const bool pressed = keypad->router_pressed;

        route_key_state(key, pressed);
        return;
    }
#endif

    const auto key = lv_indev_get_key(indev);
    const bool pressed = lv_indev_get_state(indev) == LV_INDEV_STATE_PRESSED;

    route_key_state(key, pressed);
}

#if !USE_DESKTOP
// External keyboards sit on USB or Bluetooth; the Cardputer's own is an I2C or SPI matrix chip.
bool is_built_in(int fd) {
    input_id id{};
    return ioctl(fd, EVIOCGID, &id) >= 0 && id.bustype != BUS_USB && id.bustype != BUS_BLUETOOTH;
}

bool has_nav_keys(int fd) {
    unsigned long key_bits[(KEY_MAX / (sizeof(unsigned long) * 8)) + 1] = {};
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0) {
        return false;
    }

    auto has_key = [&](int code) {
        const auto bits_per_word = static_cast<int>(sizeof(unsigned long) * 8);
        return (key_bits[code / bits_per_word] & (1UL << (code % bits_per_word))) != 0;
    };

    return has_key(KEY_ESC) || has_key(KEY_ENTER) || has_key(KEY_UP);
}

void evdev_read_cb(lv_indev_t* indev, lv_indev_data_t* data) {
    auto* keypad = static_cast<EvdevKeypad*>(lv_indev_get_driver_data(indev));
    data->continue_reading = false;
    if (!keypad) {
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

    input_event input{};
    while (read(keypad->fd, &input, sizeof(input)) == sizeof(input)) {
        if (input.type != EV_KEY) {
            continue;
        }

        if (input.value == 2) {
            continue;
        }
        const auto key = keypad->keymap.translate(input.code, input.value != 0);
        if (!key) {
            continue;
        }

        keypad->key = key;
        keypad->state = input.value ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        keypad->router_event_pending = true;
        keypad->router_key = key;
        keypad->router_pressed = keypad->state == LV_INDEV_STATE_PRESSED;
        data->continue_reading = true;
        break;
    }

    data->key = keypad->key;
    data->state = keypad->state;
}

void evdev_delete_cb(lv_event_t* event) {
    auto* indev = static_cast<lv_indev_t*>(lv_event_get_target(event));
    auto* keypad = static_cast<EvdevKeypad*>(lv_indev_get_driver_data(indev));
    if (!keypad) {
        return;
    }

    if (keypad->fd >= 0) {
        close(keypad->fd);
    }
    delete keypad;
}

lv_indev_t* create_keypad_from_fd(int fd) {
    auto* keypad = new EvdevKeypad(fd, is_built_in(fd));

    auto* indev = lv_indev_create();
    if (!indev) {
        delete keypad;
        close(fd);
        return nullptr;
    }

    lv_indev_set_type(indev, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(indev, evdev_read_cb);
    lv_indev_set_driver_data(indev, keypad);
    lv_indev_add_event_cb(indev, evdev_delete_cb, LV_EVENT_DELETE, nullptr);
    attach_key_router(indev);
    return indev;
}

lv_indev_t* try_create_keypad(const char* path) {
    if (!path || path[0] == '\0') {
        return nullptr;
    }

    const int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        LV_LOG_WARN("failed to open input device %s: %s", path, strerror(errno));
        return nullptr;
    }

    if (!has_nav_keys(fd)) {
        close(fd);
        return nullptr;
    }

    LV_LOG_INFO("using evdev key input %s", path);
    return create_keypad_from_fd(fd);
}

void discover_keypads(lv_display_t* display) {
    const char* configured_device = APP_KEY_INPUT_DEVICE;
    if (configured_device[0] != '\0') {
        auto* indev = try_create_keypad(configured_device);
        if (indev) {
            lv_indev_set_display(indev, display);
        }
        return;
    }

    auto* dir = opendir("/dev/input");
    if (!dir) {
        LV_LOG_WARN("failed to open /dev/input: %s", strerror(errno));
        return;
    }

    while (auto* entry = readdir(dir)) {
        if (std::strncmp(entry->d_name, "event", 5) != 0) {
            continue;
        }

        std::string path = "/dev/input/";
        path += entry->d_name;
        auto* indev = try_create_keypad(path.c_str());
        if (indev) {
            lv_indev_set_display(indev, display);
        }
    }

    closedir(dir);
}
#endif

} // namespace

void init_key_input(lv_display_t* display) {
#if !USE_DESKTOP
    discover_keypads(display);
#else
    LV_UNUSED(display);
#endif
}

void attach_key_router(lv_indev_t* indev) {
    if (!indev || lv_indev_get_type(indev) != LV_INDEV_TYPE_KEYPAD) {
        return;
    }

    lv_indev_add_event_cb(indev, key_event_cb, LV_EVENT_KEY, nullptr);
}

void set_key_listener(KeyListener listener, void* user_data) {
    key_listener = listener;
    key_listener_user_data = user_data;
}

void clear_key_listener(KeyListener listener, void* user_data) {
    if (key_listener == listener && key_listener_user_data == user_data) {
        key_listener = nullptr;
        key_listener_user_data = nullptr;
    }
}

} // namespace platform
