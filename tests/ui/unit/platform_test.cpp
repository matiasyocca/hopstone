/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "application_config.h"
#include "check.h"
#include "earlier_names.h"
#include "evdev_keymap.h"
#include "linux_input.h"
#include "temporary_folder.h"

#include "lvgl.h"

#include <linux/input-event-codes.h>

#include <filesystem>
#include <fstream>
#include <sstream>

namespace {

uint32_t tap(platform::EvdevKeymap& keymap, uint16_t code) {
    const auto key = keymap.translate(code, true);
    CHECK_EQ(keymap.translate(code, false), key);
    return key;
}

std::string read(const std::string& path) {
    std::ifstream input(path);
    std::stringstream text;
    text << input.rdbuf();
    return text.str();
}

void write(const std::string& path, const std::string& text) {
    std::filesystem::create_directories(std::filesystem::path(path).parent_path());
    std::ofstream(path) << text;
}

} // namespace

TEST(letters_digits_and_navigation_map) {
    platform::EvdevKeymap keymap(true);
    CHECK_EQ(tap(keymap, KEY_F), uint32_t{'f'});
    CHECK_EQ(tap(keymap, KEY_8), uint32_t{'8'});
    CHECK_EQ(tap(keymap, KEY_SPACE), uint32_t{' '});
    CHECK_EQ(tap(keymap, KEY_UP), uint32_t{LV_KEY_UP});
    CHECK_EQ(tap(keymap, KEY_ENTER), uint32_t{LV_KEY_ENTER});
    CHECK_EQ(tap(keymap, KEY_ESC), uint32_t{LV_KEY_ESC});
    CHECK_EQ(tap(keymap, KEY_HELP), platform::kKeyHelp);
    CHECK_EQ(tap(keymap, KEY_SYSRQ), platform::kKeyPrintScreen);
    CHECK_EQ(tap(keymap, KEY_FN), 0U);
}

TEST(shift_gives_capitals_and_a_release_matches_its_press) {
    platform::EvdevKeymap keymap(true);
    keymap.translate(KEY_LEFTSHIFT, true);
    CHECK_EQ(keymap.translate(KEY_A, true), uint32_t{'A'});
    keymap.translate(KEY_LEFTSHIFT, false);
    CHECK_EQ(keymap.translate(KEY_A, false), uint32_t{'A'});
    CHECK_EQ(tap(keymap, KEY_A), uint32_t{'a'});
}

TEST(the_sym_layer_exists_only_on_the_built_in_keyboard) {
    platform::EvdevKeymap built_in(true);
    platform::EvdevKeymap usb(false);
    CHECK_EQ(tap(built_in, 51), uint32_t{'&'});
    CHECK_EQ(tap(usb, 51), uint32_t{','});
    CHECK_EQ(tap(built_in, 71), uint32_t{'-'});
    CHECK_EQ(tap(built_in, 92), uint32_t{'/'});
    CHECK_EQ(tap(built_in, 93), uint32_t{'?'});
    CHECK_EQ(tap(usb, 0x2FF), 0U);
}

TEST(config_round_trip_keeps_other_lines) {
    TemporaryFolder folder;
    const auto path = folder.path() + "/sub/app.conf";
    app::ApplicationConfig config;
    config.dark_mode = true;
    config.device_name = "Zoë's Zero = [1]";
    config.download_dir = "/home/pi/My Downloads";
    std::string error;
    CHECK(app::save_application_config(path, config, error));

    app::ApplicationConfig loaded;
    CHECK(app::load_application_config(path, loaded, error));
    CHECK(loaded.dark_mode);
    CHECK_EQ(loaded.device_name, config.device_name);
    CHECK_EQ(loaded.download_dir, config.download_dir);

    std::ofstream(path) << "# mine\n[sharing]\nother=1\ndevice_name=Old\n[application]\ndark_mode=no\n";
    CHECK(app::save_application_config(path, config, error));
    CHECK_EQ(
        read(path),
        "# mine\n[sharing]\ndownload_dir=/home/pi/My Downloads\nother=1\ndevice_name=Zoë's Zero = [1]\n"
        "[application]\ndark_mode=yes\n");
}

TEST(a_broken_config_is_reported) {
    TemporaryFolder folder;
    app::ApplicationConfig config;
    std::string error;
    CHECK(!app::load_application_config(folder.path() + "/none.conf", config, error));
    std::ofstream(folder.path() + "/bad.conf") << "[application]\ndark_mode=maybe\n";
    CHECK(!app::load_application_config(folder.path() + "/bad.conf", config, error));
    CHECK(!error.empty());
}

TEST(settings_come_from_the_newest_earlier_name) {
    TemporaryFolder root;
    const auto own = root.path() + "/hopstone/hopstone.conf";
    const auto vecino = root.path() + "/vecino/vecino.conf";
    const auto oldest = root.path() + "/quickshare-zero/quickshare-zero.conf";
    write(oldest, "[sharing]\ndevice_name=Oldest\n");
    write(vecino, "# mine\n[sharing]\ndevice_name=Vecino\ndownload_dir=/home/pi/My Downloads\n");

    CHECK_EQ(app::carry_over_settings(own), vecino);
    CHECK_EQ(read(own), read(vecino));
    CHECK_EQ(read(vecino), "# mine\n[sharing]\ndevice_name=Vecino\ndownload_dir=/home/pi/My Downloads\n");
    CHECK_EQ(read(oldest), "[sharing]\ndevice_name=Oldest\n");
    CHECK(!std::filesystem::exists(own + ".new"));
}

TEST(settings_come_from_quickshare_zero_when_there_is_no_vecino) {
    TemporaryFolder root;
    const auto own = root.path() + "/hopstone/hopstone.conf";
    const auto oldest = root.path() + "/quickshare-zero/quickshare-zero.conf";
    write(oldest, "[application]\ndark_mode=yes\n");
    std::filesystem::create_directories(root.path() + "/vecino");

    CHECK_EQ(app::carry_over_settings(own), oldest);
    CHECK_EQ(read(own), "[application]\ndark_mode=yes\n");
    CHECK(std::filesystem::exists(oldest));
}

TEST(existing_settings_are_never_overwritten) {
    TemporaryFolder root;
    const auto own = root.path() + "/hopstone/hopstone.conf";
    write(own, "");
    write(root.path() + "/vecino/vecino.conf", "[sharing]\ndevice_name=Vecino\n");

    CHECK_EQ(app::carry_over_settings(own), "");
    CHECK_EQ(read(own), "");
}

TEST(nothing_is_carried_over_without_earlier_files_or_a_folder_of_its_own) {
    TemporaryFolder root;
    CHECK_EQ(app::carry_over_settings(root.path() + "/hopstone/hopstone.conf"), "");
    CHECK(!std::filesystem::exists(root.path() + "/hopstone"));

    write(root.path() + "/vecino/vecino.conf", "");
    CHECK_EQ(app::carry_over_settings(root.path() + "/etc/hopstone.conf"), "");
    CHECK(!std::filesystem::exists(root.path() + "/etc"));
}

TEST(the_log_is_carried_over_with_its_older_part_and_stays_private) {
    TemporaryFolder root;
    const auto own = root.path() + "/hopstone/engine.log";
    const auto vecino = root.path() + "/vecino/engine.log";
    write(vecino, "new\n");
    write(vecino + ".1", "old\n");
    write(root.path() + "/quickshare-zero/engine.log", "oldest\n");
    std::filesystem::permissions(vecino,
                                 std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);

    CHECK_EQ(app::carry_over_log(own), vecino);
    CHECK_EQ(read(own), "new\n");
    CHECK_EQ(read(own + ".1"), "old\n");
    CHECK_EQ(read(vecino), "new\n");
    CHECK((std::filesystem::status(own).permissions() & std::filesystem::perms::others_all) ==
          std::filesystem::perms::none);

    write(own, "mine\n");
    CHECK_EQ(app::carry_over_log(own), "");
    CHECK_EQ(read(own), "mine\n");
}
