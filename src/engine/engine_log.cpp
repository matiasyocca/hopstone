/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "engine_log.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace engine {

EngineLog::EngineLog(std::size_t limit) : limit_(limit) {
}

EngineLog::~EngineLog() {
    close();
}

bool EngineLog::open(const std::string& path) {
    close();
    path_ = path;
    std::error_code error;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), error);
    return reopen(false);
}

void EngineLog::write(std::string_view bytes) {
    if (bytes.size() > limit_) {
        bytes.remove_prefix(bytes.size() - limit_);
    }
    if (fd_ >= 0 && size_ + bytes.size() > limit_) {
        close();
        std::rename(path_.c_str(), (path_ + ".1").c_str());
        reopen(true);
    }
    if (fd_ < 0) {
        return;
    }
    const auto written = ::write(fd_, bytes.data(), bytes.size());
    if (written > 0) {
        size_ += static_cast<std::size_t>(written);
    }
}

void EngineLog::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

const std::string& EngineLog::path() const {
    return path_;
}

bool EngineLog::reopen(bool truncate) {
    // Owner only: the log can name devices, files and networks.
    fd_ = ::open(path_.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | (truncate ? O_TRUNC : 0), 0600);
    struct stat info{};
    size_ = fd_ >= 0 && fstat(fd_, &info) == 0 ? static_cast<std::size_t>(info.st_size) : 0;
    return fd_ >= 0;
}

std::string default_log_path() {
    std::filesystem::path root;
    if (const char* state_home = std::getenv("XDG_STATE_HOME"); state_home && state_home[0] == '/') {
        root = state_home;
    }
    else if (const char* home = std::getenv("HOME"); home && home[0] == '/') {
        root = std::filesystem::path(home) / ".local" / "state";
    }
    else {
        root = "/tmp";
    }
    return (root / "hopstone" / "engine.log").string();
}

} // namespace engine
