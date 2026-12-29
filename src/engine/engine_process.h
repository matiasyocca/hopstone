/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include "engine_log.h"
#include "line_framer.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <sys/types.h>

namespace engine {

// The engine child process. Nothing here blocks: call poll() from the UI loop.
class EngineProcess {
public:
    struct Output {
        std::vector<std::string> lines;
        std::size_t dropped_lines{0};
        bool exited{false};
        std::string exit_status;
    };

    EngineProcess() = default;
    ~EngineProcess();

    EngineProcess(const EngineProcess&) = delete;
    EngineProcess& operator=(const EngineProcess&) = delete;

    bool start(const std::string& program, const std::string& log_path, std::string& error);
    void send(const std::string& line);
    Output poll();

    // Closes stdin, which asks the engine to clean up and exit, and kills it if it
    // takes too long. Call until it returns true.
    bool stop(uint64_t now_ms);
    void kill_now();
    bool running() const;

private:
    void flush_input();
    void read_output(Output& output, std::size_t limit);
    void read_log(std::size_t limit);
    void reap(Output& output);
    void close_pipes();

    pid_t pid_{-1};
    int input_{-1};
    int output_{-1};
    int log_input_{-1};
    std::string pending_;
    LineFramer framer_;
    EngineLog log_;
    uint64_t stop_started_ms_{0};
    bool stopping_{false};
    bool terminated_{false};
};

// $QUICKSHARE_ENGINE, else the installed engine, else one next to this program.
std::string find_engine();

} // namespace engine
