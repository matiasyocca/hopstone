/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "transfer_rate.h"

#include <cmath>

namespace model {
namespace {

constexpr uint64_t kWindowMs = 5000;
constexpr uint64_t kMinimumMs = 800;

} // namespace

void TransferRate::reset() {
    samples_.clear();
}

void TransferRate::add(uint64_t now_ms, uint64_t done) {
    if (!samples_.empty() && done < samples_.back().done) {
        samples_.clear();
    }
    samples_.push_back({now_ms, done});
    while (samples_.size() > 2 && now_ms - samples_[1].time_ms >= kWindowMs) {
        samples_.pop_front();
    }
}

std::optional<double> TransferRate::bytes_per_second(uint64_t now_ms) const {
    if (samples_.empty()) {
        return std::nullopt;
    }
    if (now_ms > samples_.back().time_ms + kWindowMs) {
        return 0.0;
    }
    const auto elapsed = now_ms - samples_.front().time_ms;
    if (elapsed < kMinimumMs) {
        return std::nullopt;
    }
    return static_cast<double>(samples_.back().done - samples_.front().done) * 1000.0 /
           static_cast<double>(elapsed);
}

std::optional<uint64_t> TransferRate::seconds_left(uint64_t now_ms, uint64_t done, uint64_t total) const {
    const auto speed = bytes_per_second(now_ms);
    if (!speed || *speed < 1.0 || done > total) {
        return std::nullopt;
    }
    return static_cast<uint64_t>(std::ceil(static_cast<double>(total - done) / *speed));
}

} // namespace model
