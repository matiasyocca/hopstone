/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "application_config.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <vector>

namespace app {
namespace {

std::string trim(std::string value) {
    const auto is_not_space = [](unsigned char character) {
        return !std::isspace(character);
    };

    value.erase(value.begin(), std::find_if(value.begin(), value.end(), is_not_space));
    value.erase(std::find_if(value.rbegin(), value.rend(), is_not_space).base(), value.end());
    return value;
}

std::string lowercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

bool parse_bool(const std::string& value, bool& result) {
    const auto normalized = lowercase(trim(value));
    if (normalized == "yes" || normalized == "true" || normalized == "1") {
        result = true;
        return true;
    }
    if (normalized == "no" || normalized == "false" || normalized == "0") {
        result = false;
        return true;
    }
    return false;
}

bool is_header(const std::string& normalized) {
    return normalized.size() >= 2 && normalized.front() == '[' && normalized.back() == ']';
}

bool is_key(const std::string& line, const std::string& expected) {
    const auto separator = line.find('=');
    return separator != std::string::npos && lowercase(trim(line.substr(0, separator))) == expected;
}

// Replaces one setting and leaves every other line, including comments, as it was.
void set_value(std::vector<std::string>& lines,
               const std::string& section,
               const std::string& key,
               const std::string& value) {
    const auto entry = key + "=" + value;
    const auto header = std::find_if(lines.begin(), lines.end(), [&](const std::string& line) {
        const auto normalized = trim(line);
        return is_header(normalized) && lowercase(trim(normalized.substr(1, normalized.size() - 2))) == section;
    });
    if (header == lines.end()) {
        if (!lines.empty() && !lines.back().empty()) {
            lines.emplace_back();
        }
        lines.push_back("[" + section + "]");
        lines.push_back(entry);
        return;
    }
    const auto begin = header + 1;
    const auto end = std::find_if(begin, lines.end(), [](const std::string& line) {
        return is_header(trim(line));
    });
    const auto existing = std::find_if(begin, end, [&](const std::string& line) {
        return is_key(line, key);
    });
    if (existing != end) {
        *existing = entry;
    }
    else {
        lines.insert(begin, entry);
    }
}

} // namespace

bool load_application_config(const std::string& path,
                             ApplicationConfig& config,
                             std::string& error) {
    error.clear();
    std::ifstream input(path);
    if (!input) {
        error = "could not open file";
        return false;
    }

    std::string section;
    std::string line;
    std::size_t line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        line = trim(line);
        if (line.empty() || line.front() == '#' || line.front() == ';') {
            continue;
        }

        if (line.front() == '[' && line.back() == ']') {
            section = lowercase(trim(line.substr(1, line.size() - 2)));
            continue;
        }

        const auto separator = line.find('=');
        if (separator == std::string::npos) {
            continue;
        }

        const auto key = lowercase(trim(line.substr(0, separator)));
        if (section == "application" && key == "dark_mode") {
            if (!parse_bool(line.substr(separator + 1), config.dark_mode)) {
                error = "invalid dark_mode value at line " + std::to_string(line_number);
                return false;
            }
        }
        else if (section == "sharing" && key == "device_name") {
            config.device_name = trim(line.substr(separator + 1));
        }
        else if (section == "sharing" && key == "download_dir") {
            config.download_dir = trim(line.substr(separator + 1));
        }
    }

    return true;
}

bool save_application_config(const std::string& path,
                             const ApplicationConfig& config,
                             std::string& error) {
    error.clear();

    const std::filesystem::path config_path(path);
    const auto parent = config_path.parent_path();
    if (!parent.empty()) {
        std::error_code filesystem_error;
        std::filesystem::create_directories(parent, filesystem_error);
        if (filesystem_error) {
            error = "could not create parent directory: " + filesystem_error.message();
            return false;
        }
    }

    std::vector<std::string> lines;
    std::ifstream input(path);
    std::string line;
    while (std::getline(input, line)) {
        lines.push_back(line);
    }

    input.close();

    set_value(lines, "application", "dark_mode", config.dark_mode ? "yes" : "no");
    if (!config.device_name.empty()) {
        set_value(lines, "sharing", "device_name", config.device_name);
    }
    if (!config.download_dir.empty()) {
        set_value(lines, "sharing", "download_dir", config.download_dir);
    }

    // Write beside the file and rename, so a power cut cannot leave half a config.
    const auto temporary = path + ".new";
    std::ofstream output(temporary, std::ios::trunc);
    if (!output) {
        error = "could not open file for writing";
        return false;
    }
    for (const auto& updated_line : lines) {
        output << updated_line << '\n';
    }
    output.close();
    if (!output) {
        error = "failed while writing file";
        return false;
    }
    std::error_code rename_error;
    std::filesystem::rename(temporary, config_path, rename_error);
    if (rename_error) {
        error = "could not replace file: " + rename_error.message();
        return false;
    }

    return true;
}

} // namespace app
