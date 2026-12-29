/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace engine {

// Keeps the engine's stderr in one file plus one older file, each at most limit bytes.
class EngineLog {
public:
    static constexpr std::size_t kDefaultLimit = 512U * 1024U;

    explicit EngineLog(std::size_t limit = kDefaultLimit);
    ~EngineLog();

    EngineLog(const EngineLog&) = delete;
    EngineLog& operator=(const EngineLog&) = delete;

    bool open(const std::string& path);
    void write(std::string_view bytes);
    void close();
    const std::string& path() const;

private:
    bool reopen(bool truncate);

    std::size_t limit_;
    std::string path_;
    std::size_t size_{0};
    int fd_{-1};
};

// $XDG_STATE_HOME/hopstone/engine.log, or under ~/.local/state.
std::string default_log_path();

} // namespace engine
