/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "check.h"
#include "engine_log.h"
#include "engine_process.h"
#include "protocol.h"
#include "temporary_folder.h"

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <functional>
#include <thread>

#include <sys/stat.h>

namespace {

uint64_t now_ms() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

struct Collected {
    std::vector<std::string> lines;
    std::size_t dropped{0};
    std::string exit_status;
};

Collected collect(engine::EngineProcess& process, const std::function<bool(const Collected&)>& enough) {
    Collected all;
    const auto deadline = now_ms() + 15000;
    while (now_ms() < deadline && !enough(all)) {
        auto output = process.poll();
        all.lines.insert(all.lines.end(), output.lines.begin(), output.lines.end());
        all.dropped += output.dropped_lines;
        if (output.exited) {
            all.exit_status = output.exit_status;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return all;
}

uint64_t stop(engine::EngineProcess& process) {
    const auto start = now_ms();
    while (!process.stop(now_ms())) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return now_ms() - start;
}

std::string script(const TemporaryFolder& folder, const std::string& body) {
    const auto path = folder.file("engine.sh");
    std::ofstream(path) << "#!/bin/bash\n" << body << "\n";
    chmod(path.c_str(), 0755);
    return path;
}

} // namespace

TEST(the_fake_engine_starts_answers_and_quits_when_stdin_closes) {
    TemporaryFolder folder;
    setenv("FAKE_SPEED", "20", 1);
    engine::EngineProcess process;
    std::string error;
    CHECK(process.start(FAKE_ENGINE, folder.path() + "/state/engine.log", error));
    auto output = collect(process, [](const Collected& all) { return all.lines.size() >= 2; });
    const auto ready = engine::parse_event(output.lines.at(0));
    CHECK(ready.event && std::holds_alternative<engine::Ready>(*ready.event));

    process.send(engine::encode_command(engine::Discover{true}));
    output = collect(process, [](const Collected& all) {
        return !all.lines.empty() && all.lines.back().find("\"device\"") != std::string::npos;
    });
    CHECK(!output.lines.empty());
    CHECK(stop(process) < 3000);
    CHECK(!process.running());
    CHECK(std::filesystem::file_size(folder.path() + "/state/engine.log") > 0);
}

TEST(last_words_before_a_crash_are_kept) {
    TemporaryFolder folder;
    engine::EngineProcess process;
    std::string error;
    CHECK(process.start(script(folder, "echo one; echo two; exit 7"), folder.path() + "/log", error));
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    const auto output = process.poll();
    CHECK_EQ(output.lines.size(), std::size_t{2});
    CHECK(output.exited);
    CHECK_EQ(output.exit_status, "code 7");
    CHECK(!process.running());
}

TEST(a_stubborn_engine_is_killed) {
    TemporaryFolder folder;
    engine::EngineProcess process;
    std::string error;
    CHECK(process.start(script(folder, "trap '' TERM; echo up; while true; do sleep 0.1; done"),
                        folder.path() + "/log",
                        error));
    collect(process, [](const Collected& all) { return !all.lines.empty(); });
    const auto took = stop(process);
    CHECK(took >= 5000);
    CHECK(took < 7000);
}

TEST(an_engine_that_never_reads_does_not_block_us) {
    TemporaryFolder folder;
    engine::EngineProcess process;
    std::string error;
    CHECK(process.start(script(folder, "sleep 60"), folder.path() + "/log", error));
    const auto start = now_ms();
    process.send(std::string(2 * 1024 * 1024, 'x') + "\n");
    process.poll();
    CHECK(now_ms() - start < 500);
}

TEST(huge_output_is_read_in_pieces) {
    TemporaryFolder folder;
    engine::EngineProcess process;
    std::string error;
    CHECK(process.start(
        script(folder,
               "head -c 6000000 /dev/zero | tr '\\0' x; echo; head -c 3000000 /dev/zero | tr '\\0' y; echo"),
        folder.path() + "/log",
        error));
    const auto output = collect(process, [](const Collected& all) { return !all.exit_status.empty(); });
    CHECK_EQ(output.dropped, std::size_t{1});
    CHECK_EQ(output.lines.size(), std::size_t{1});
    CHECK_EQ(output.lines.at(0).size(), std::size_t{3000000});
}

TEST(a_missing_engine_is_an_error_not_a_crash) {
    TemporaryFolder folder;
    engine::EngineProcess process;
    std::string error;
    CHECK(!process.start("/nonexistent/engine", folder.path() + "/log", error));
    CHECK(!error.empty());
    CHECK(!process.running());
}

TEST(the_log_stays_within_its_limit) {
    TemporaryFolder folder;
    const auto path = folder.path() + "/state/engine.log";
    engine::EngineLog log(1000);
    CHECK(log.open(path));
    for (int i = 0; i < 100; ++i) {
        log.write(std::string(99, 'x') + "\n");
    }
    log.write(std::string(5000, 'y'));
    CHECK(std::filesystem::file_size(path) <= 1000);
    CHECK(std::filesystem::file_size(path + ".1") <= 1000);
    struct stat info{};
    CHECK_EQ(stat(path.c_str(), &info), 0);
    CHECK_EQ(info.st_mode & 0777U, 0600U);
}
