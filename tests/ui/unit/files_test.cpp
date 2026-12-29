/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "check.h"
#include "file_browser.h"
#include "file_selection.h"
#include "temporary_folder.h"
#include "text.h"
#include "transfer_rate.h"

#include <filesystem>
#include <limits>

using namespace model;

namespace {

std::string names(const FileBrowser& browser) {
    std::string result;
    for (const auto& entry : browser.entries()) {
        result += entry.name + (entry.directory ? "/ " : " ");
    }
    return result;
}

} // namespace

TEST(selection_counts_and_adds_sizes) {
    FileSelection selection;
    CHECK(selection.empty());
    selection.toggle("/a", 10);
    selection.toggle("/b", 5);
    CHECK_EQ(selection.count(), std::size_t{2});
    CHECK_EQ(selection.bytes(), 15U);
    selection.toggle("/a", 10);
    CHECK(!selection.contains("/a"));
    CHECK_EQ(selection.bytes(), 5U);
    selection.add("/b", 7);
    CHECK_EQ(selection.count(), std::size_t{1});
    CHECK_EQ(selection.bytes(), 7U);
    selection.add("/c", std::numeric_limits<uint64_t>::max());
    CHECK_EQ(selection.bytes(), std::numeric_limits<uint64_t>::max());
}

TEST(selection_handles_a_thousand_files) {
    FileSelection selection;
    for (int i = 0; i < 1000; ++i) {
        selection.add("/f" + std::to_string(i), 2500);
    }
    CHECK_EQ(selection.count(), std::size_t{1000});
    CHECK_EQ(selection.bytes(), 2500000U);
    CHECK_EQ(selection.paths().size(), std::size_t{1000});
}

TEST(selection_refresh_drops_missing_files_and_updates_sizes) {
    TemporaryFolder folder;
    FileSelection selection;
    selection.add(folder.file("kept", 20), 1);
    selection.add(folder.path() + "/gone", 5);
    selection.add(folder.folder("now-a-folder"), 5);
    CHECK_EQ(selection.refresh(), std::size_t{2});
    CHECK_EQ(selection.count(), std::size_t{1});
    CHECK_EQ(selection.bytes(), 20U);
}

TEST(browser_sorts_folders_first_and_hides_dot_files) {
    TemporaryFolder folder;
    folder.file("b.txt", 3);
    folder.file("A.txt", 4);
    folder.file(".secret");
    folder.folder("zeta");
    folder.folder("Alpha");
    std::filesystem::create_symlink("/nonexistent", folder.path() + "/broken");

    FileBrowser browser(FileBrowser::Show::FilesAndFolders);
    browser.start(folder.path());
    CHECK_EQ(names(browser), "../ Alpha/ zeta/ A.txt b.txt ");
    CHECK_EQ(browser.selected()->name, "Alpha");
    CHECK_EQ(browser.entries().at(3).size, 4U);

    browser.move(2);
    browser.toggle_hidden();
    CHECK_EQ(names(browser), "../ Alpha/ zeta/ .secret A.txt b.txt ");
    CHECK_EQ(browser.selected()->name, "A.txt");
}

TEST(browser_goes_down_and_up_and_remembers_the_folder) {
    TemporaryFolder folder;
    folder.folder("a");
    folder.file("b/c/file.txt");

    FileBrowser browser(FileBrowser::Show::FilesAndFolders);
    browser.start(folder.path());
    CHECK(browser.at_exit());
    browser.move(1);
    CHECK(browser.open_selected());
    CHECK_EQ(browser.path(), folder.path() + "/b");
    CHECK(!browser.at_exit());
    CHECK(browser.go_up());
    CHECK_EQ(browser.selected()->name, "b");
    CHECK(browser.at_exit());

    browser.move(-100);
    CHECK(browser.selected()->parent);
    CHECK(browser.open_selected());
    CHECK_EQ(browser.path(), std::filesystem::path(folder.path()).parent_path().string());
    CHECK(browser.open("/"));
    CHECK(browser.at_exit());
    CHECK(!browser.go_up());
    browser.move(100000);
    CHECK_EQ(browser.cursor(), browser.entries().size() - 1);
}

TEST(browser_survives_missing_and_vanished_folders) {
    TemporaryFolder folder;
    FileBrowser browser(FileBrowser::Show::FoldersOnly);
    browser.start(folder.path() + "/Downloads/Hopstone");
    CHECK_EQ(browser.path(), folder.path());

    folder.file("sub/file.txt");
    CHECK(browser.open(folder.path() + "/sub"));
    CHECK_EQ(names(browser), "../ ");
    std::filesystem::remove_all(folder.path() + "/sub");
    browser.reload();
    CHECK_EQ(browser.path(), folder.path());
    CHECK(!browser.open(folder.path() + "/sub"));
    CHECK_EQ(browser.path(), folder.path());
}

TEST(rate_needs_a_moment_and_notices_a_stall) {
    TransferRate rate;
    CHECK(!rate.bytes_per_second(0));
    rate.add(0, 0);
    rate.add(100, 100);
    CHECK(!rate.bytes_per_second(100));
    rate.add(1000, 1000);
    CHECK_EQ(rate.bytes_per_second(1000).value(), 1000.0);
    CHECK_EQ(rate.seconds_left(1000, 1000, 5500).value(), 5U);
    CHECK_EQ(rate.bytes_per_second(20000).value(), 0.0);
    CHECK(!rate.seconds_left(20000, 1000, 5500));
}

TEST(rate_follows_the_last_seconds_only) {
    TransferRate rate;
    for (uint64_t second = 0; second <= 20; ++second) {
        rate.add(second * 1000, second * 100);
    }
    for (uint64_t second = 21; second <= 40; ++second) {
        rate.add(second * 1000, 2000 + (second - 20) * 5000);
    }
    CHECK_EQ(rate.bytes_per_second(40000).value(), 5000.0);
}
