/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "earlier_names.h"

#include "logger.h"

#include <array>
#include <filesystem>
#include <system_error>

namespace app {
namespace {

namespace fs = std::filesystem;

constexpr const char* kFolder = "hopstone";
// Newest first.
constexpr std::array<const char*, 2> kEarlierNames = {"vecino", "quickshare-zero"};

// Copies beside the target and renames, so a power cut cannot leave half a file.
bool copy_into_place(const fs::path& source, const fs::path& target) {
    std::error_code error;
    if (fs::exists(fs::symlink_status(target, error))) {
        return false;
    }
    const fs::path temporary = target.string() + ".new";
    fs::create_directories(target.parent_path(), error);
    if (!error) {
        fs::copy_file(source, temporary, fs::copy_options::overwrite_existing, error);
    }
    if (!error) {
        fs::rename(temporary, target, error);
    }
    if (error) {
        LOG_WARN("could not copy {} to {}: {}", source.string(), target.string(), error.message());
        std::error_code ignored;
        fs::remove(temporary, ignored);
        return false;
    }
    LOG_INFO("copied {} to {}", source.string(), target.string());
    return true;
}

// Without a home folder the path is a system file, which has no earlier copy to look for.
bool in_own_folder(const fs::path& path) {
    return path.is_absolute() && path.parent_path().filename() == kFolder;
}

} // namespace

std::string carry_over_settings(const std::string& config_path) {
    const fs::path target(config_path);
    if (!in_own_folder(target)) {
        return {};
    }
    for (const std::string name : kEarlierNames) {
        const auto source = target.parent_path().parent_path() / name / (name + ".conf");
        std::error_code error;
        if (fs::is_regular_file(source, error)) {
            return copy_into_place(source, target) ? source.string() : std::string();
        }
    }
    return {};
}

std::string carry_over_log(const std::string& log_path) {
    const fs::path target(log_path);
    if (!in_own_folder(target)) {
        return {};
    }
    for (const std::string name : kEarlierNames) {
        const auto source = target.parent_path().parent_path() / name / target.filename();
        std::error_code error;
        if (!fs::is_regular_file(source, error)) {
            continue;
        }
        if (!copy_into_place(source, target)) {
            return {};
        }
        const fs::path older = source.string() + ".1";
        if (fs::is_regular_file(older, error)) {
            copy_into_place(older, target.string() + ".1");
        }
        return source.string();
    }
    return {};
}

} // namespace app
