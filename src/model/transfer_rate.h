/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <cstdint>
#include <deque>
#include <optional>

namespace model {

// Average speed over the last few seconds, so one slow packet does not make the
// time left jump around, but a stall shows up quickly.
class TransferRate {
public:
    void reset();
    void add(uint64_t now_ms, uint64_t done);

    std::optional<double> bytes_per_second(uint64_t now_ms) const;
    std::optional<uint64_t> seconds_left(uint64_t now_ms, uint64_t done, uint64_t total) const;

private:
    struct Sample {
        uint64_t time_ms;
        uint64_t done;
    };
    std::deque<Sample> samples_;
};

} // namespace model
