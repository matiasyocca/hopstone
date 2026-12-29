/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "check.h"
#include "text.h"

using namespace model::text;

TEST(plain_and_accented_text_is_untouched) {
    CHECK_EQ(sanitize("Crème brûlée, «déjà vu»? Zürich.jpg"), "Crème brûlée, «déjà vu»? Zürich.jpg");
    CHECK_EQ(sanitize("日本語 😀"), "日本語 😀");
}

TEST(control_characters_and_newlines_become_harmless) {
    CHECK_EQ(sanitize("a\nb\r\n\tc"), "a b c");
    CHECK_EQ(sanitize(std::string("a\0b\x1b[31m\x07", 9)), "ab[31m");
    CHECK_EQ(sanitize("\xC2\x9B"
                      "31m"),
             "31m"); // C1 control
    CHECK_EQ(sanitize(" \n\t "), "");
}

TEST(bidi_and_invisible_characters_are_removed) {
    CHECK_EQ(sanitize("photo\u202Egpj.exe\u202C"), "photogpj.exe");
    CHECK_EQ(sanitize("\u2066a\u2069\u200Eb\u200F\u061Cc"), "abc");
    CHECK_EQ(sanitize("a\u200Bb\u200D\uFEFFc\u00ADd"), "abcd");
}

TEST(private_use_characters_cannot_draw_icons) {
    CHECK_EQ(sanitize("\uE184 Trusted"), "Trusted");
    CHECK_EQ(sanitize("\U000F0001x"), "x");
}

TEST(separate_accents_are_joined_and_piles_are_limited) {
    CHECK_EQ(sanitize("e\u0301clair, Sa\u0303o Paulo"), "éclair, São Paulo");
    std::string pile = "Z";
    for (int i = 0; i < 50; ++i) {
        pile += "\u0301";
    }
    CHECK_EQ(codepoint_count(sanitize(pile)), std::size_t{3});
}

TEST(invalid_utf8_is_repaired) {
    CHECK_EQ(repair_utf8("a\xFF"
                         "b"),
             "a\uFFFDb");
    CHECK_EQ(repair_utf8("\xC3"), "\uFFFD");
    CHECK_EQ(repair_utf8("\xE2\x82"), "\uFFFD");
    CHECK_EQ(repair_utf8("\xC0\xAF"), "\uFFFD\uFFFD"); // overlong slash
    CHECK_EQ(repair_utf8("\xED\xA0\x80"), "\uFFFD");   // surrogate
    CHECK(valid_utf8(repair_utf8("\xF4\x90\x80\x80 \xF0\x9F\x98")));
    CHECK(!valid_utf8("\xFF"));
    CHECK(valid_utf8("ü"));
}

TEST(long_text_is_cut_on_a_character) {
    CHECK_EQ(sanitize("über naïve", 3), "übe…");
    CHECK_EQ(sanitize("abc", 3), "abc");
    CHECK_EQ(codepoint_count(sanitize(std::string(100000, 'x'), 256)), std::size_t{257});
}

TEST(multi_line_text_keeps_its_lines) {
    CHECK_EQ(sanitize("\n\none\r\ntwo\n\n\n\nthree\n", 100, Lines::Multi), "one\ntwo\n\nthree");
}

TEST(backspace_removes_whole_characters) {
    std::string name = "Aü😀";
    pop_codepoint(name);
    CHECK_EQ(name, "Aü");
    pop_codepoint(name);
    CHECK_EQ(name, "A");
    pop_codepoint(name);
    pop_codepoint(name);
    CHECK_EQ(name, "");
}

TEST(sizes_speeds_and_times_read_well) {
    CHECK_EQ(format_size(0), "0 B");
    CHECK_EQ(format_size(999), "999 B");
    CHECK_EQ(format_size(1000), "1.0 kB");
    CHECK_EQ(format_size(999999), "1.0 MB");
    CHECK_EQ(format_size(3601200), "3.6 MB");
    CHECK_EQ(format_size(123456789), "123 MB");
    CHECK_EQ(format_size(UINT64_MAX), "18447 PB");
    CHECK_EQ(format_speed(-5.0), "0 B/s");
    CHECK_EQ(format_remaining(59), "59 s left");
    CHECK_EQ(format_remaining(61), "2 min left");
    CHECK_EQ(format_remaining(3700), "1 h 2 min left");
    CHECK_EQ(format_remaining(UINT64_MAX / 2), "over a day left");
    CHECK_EQ(format_count(1, "file", "files"), "1 file");
    CHECK_EQ(format_count(1000, "file", "files"), "1000 files");
}

TEST(home_is_abbreviated_only_as_a_whole_folder) {
    CHECK_EQ(abbreviate_home("/home/pi/a", "/home/pi"), "~/a");
    CHECK_EQ(abbreviate_home("/home/pi", "/home/pi"), "~");
    CHECK_EQ(abbreviate_home("/home/pio/a", "/home/pi"), "/home/pio/a");
    CHECK_EQ(abbreviate_home("/etc", "/"), "/etc");
    CHECK_EQ(file_name("/a/b.txt"), "b.txt");
}
