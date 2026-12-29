/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "engine_process.h"

#include <array>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace engine {
namespace {

constexpr const char* kInstalledEngine = "/usr/lib/hopstone/quickshare-engine";
constexpr std::size_t kReadPerPoll = 256U * 1024U;
// Restoring Wi-Fi after a direct link takes the engine a few seconds.
constexpr uint64_t kStopGraceMs = 5000;
constexpr uint64_t kTerminateGraceMs = 500;

void close_fd(int& fd) {
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
}

struct Pipe {
    int read_end{-1};
    int write_end{-1};

    ~Pipe() {
        close_fd(read_end);
        close_fd(write_end);
    }

    bool open() {
        std::array<int, 2> ends{};
        if (::pipe(ends.data()) != 0) {
            return false;
        }
        // Keep clear of 0 to 2, which the child replaces, in case we were started without them.
        read_end = fcntl(ends[0], F_DUPFD_CLOEXEC, 3);
        write_end = fcntl(ends[1], F_DUPFD_CLOEXEC, 3);
        ::close(ends[0]);
        ::close(ends[1]);
        return read_end >= 0 && write_end >= 0;
    }
};

int release(int& fd) {
    const int value = fd;
    fd = -1;
    return value;
}

void set_nonblocking(int fd) {
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
}

bool executable(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error) && ::access(path.c_str(), X_OK) == 0;
}

} // namespace

EngineProcess::~EngineProcess() {
    kill_now();
    if (pid_ > 0) {
        int status = 0;
        while (waitpid(pid_, &status, 0) < 0 && errno == EINTR) {
        }
        pid_ = -1;
    }
    close_pipes();
}

bool EngineProcess::start(const std::string& program, const std::string& log_path, std::string& error) {
    if (running()) {
        error = "already running";
        return false;
    }
    close_pipes();
    framer_.reset();
    pending_.clear();
    stopping_ = false;
    terminated_ = false;
    log_.open(log_path);

    Pipe input;
    Pipe output;
    Pipe log;
    if (!input.open() || !output.open() || !log.open()) {
        error = std::strerror(errno);
        return false;
    }

    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attributes;
    posix_spawn_file_actions_init(&actions);
    posix_spawnattr_init(&attributes);
    posix_spawn_file_actions_adddup2(&actions, input.read_end, STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&actions, output.write_end, STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, log.write_end, STDERR_FILENO);

    sigset_t defaults;
    sigset_t mask;
    sigemptyset(&defaults);
    sigaddset(&defaults, SIGPIPE);
    sigaddset(&defaults, SIGTERM);
    sigaddset(&defaults, SIGINT);
    sigemptyset(&mask);
    posix_spawnattr_setsigdefault(&attributes, &defaults);
    posix_spawnattr_setsigmask(&attributes, &mask);
    // Its own process group: APPLaunch ends an app by signalling the app's whole
    // group, and the engine must live long enough to give Wi-Fi back.
    posix_spawnattr_setpgroup(&attributes, 0);
    posix_spawnattr_setflags(&attributes,
                             POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETPGROUP);

    std::array<char*, 2> arguments = {const_cast<char*>(program.c_str()), nullptr};
    const int result = posix_spawn(&pid_, program.c_str(), &actions, &attributes, arguments.data(), environ);
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    if (result != 0) {
        pid_ = -1;
        error = std::strerror(result);
        return false;
    }

    input_ = release(input.write_end);
    output_ = release(output.read_end);
    log_input_ = release(log.read_end);
    set_nonblocking(input_);
    set_nonblocking(output_);
    set_nonblocking(log_input_);
    return true;
}

void EngineProcess::send(const std::string& line) {
    if (input_ < 0) {
        return;
    }
    pending_ += line;
    flush_input();
}

EngineProcess::Output EngineProcess::poll() {
    Output output;
    if (pid_ <= 0) {
        return output;
    }
    flush_input();
    // Reap first: whatever an exited engine wrote is then complete in the pipes.
    reap(output);
    read_output(output, kReadPerPoll);
    read_log(kReadPerPoll);
    output.dropped_lines = framer_.take_dropped();

    if (output.exited) {
        close_pipes();
    }
    else if (output_ < 0) {
        // Without its stdout the engine is of no use, and nothing else would notice.
        kill_now();
    }
    return output;
}

bool EngineProcess::stop(uint64_t now_ms) {
    if (!running()) {
        return true;
    }
    if (!stopping_) {
        stopping_ = true;
        stop_started_ms_ = now_ms;
        flush_input();
        close_fd(input_);
    }
    const auto elapsed = now_ms - stop_started_ms_;
    if (elapsed >= kStopGraceMs + kTerminateGraceMs) {
        kill_now();
    }
    else if (elapsed >= kStopGraceMs && !terminated_) {
        terminated_ = true;
        ::kill(-pid_, SIGTERM);
    }
    poll();
    return !running();
}

void EngineProcess::kill_now() {
    if (pid_ > 0) {
        ::kill(-pid_, SIGKILL);
    }
}

bool EngineProcess::running() const {
    return pid_ > 0;
}

void EngineProcess::flush_input() {
    while (input_ >= 0 && !pending_.empty()) {
        const auto written = ::write(input_, pending_.data(), pending_.size());
        if (written > 0) {
            pending_.erase(0, static_cast<std::size_t>(written));
            continue;
        }
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
            pending_.clear();
            close_fd(input_);
        }
        return;
    }
}

void EngineProcess::read_output(Output& output, std::size_t limit) {
    std::array<char, 16384> buffer{};
    std::size_t total = 0;
    while (output_ >= 0 && total < limit) {
        const auto count = ::read(output_, buffer.data(), buffer.size());
        if (count > 0) {
            total += static_cast<std::size_t>(count);
            for (auto& line : framer_.feed({buffer.data(), static_cast<std::size_t>(count)})) {
                output.lines.push_back(std::move(line));
            }
            continue;
        }
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) {
            close_fd(output_);
        }
        return;
    }
}

void EngineProcess::read_log(std::size_t limit) {
    std::array<char, 8192> buffer{};
    std::size_t total = 0;
    while (log_input_ >= 0 && total < limit) {
        const auto count = ::read(log_input_, buffer.data(), buffer.size());
        if (count > 0) {
            total += static_cast<std::size_t>(count);
            log_.write({buffer.data(), static_cast<std::size_t>(count)});
            continue;
        }
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) {
            close_fd(log_input_);
        }
        return;
    }
}

void EngineProcess::reap(Output& output) {
    int status = 0;
    const auto result = waitpid(pid_, &status, WNOHANG);
    if (result == 0 || (result < 0 && errno == EINTR)) {
        return;
    }
    pid_ = -1;
    output.exited = true;
    if (result < 0) {
        output.exit_status = "unknown";
    }
    else if (WIFSIGNALED(status)) {
        output.exit_status = "signal " + std::to_string(WTERMSIG(status));
    }
    else {
        output.exit_status = "code " + std::to_string(WEXITSTATUS(status));
    }
}

void EngineProcess::close_pipes() {
    close_fd(input_);
    close_fd(output_);
    close_fd(log_input_);
}

std::string find_engine() {
    if (const char* configured = std::getenv("QUICKSHARE_ENGINE"); configured && configured[0] != '\0') {
        return configured;
    }
    if (executable(kInstalledEngine)) {
        return kInstalledEngine;
    }
    std::error_code error;
    const auto self = std::filesystem::read_symlink("/proc/self/exe", error);
    if (!error) {
        const auto sibling = self.parent_path() / "quickshare-engine";
        if (executable(sibling)) {
            return sibling.string();
        }
    }
    return kInstalledEngine;
}

} // namespace engine
