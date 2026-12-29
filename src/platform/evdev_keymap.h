/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace platform {

// Turns Linux key codes into LV_KEY_* values or ASCII characters.
class EvdevKeymap {
public:
    // The Cardputer's own keyboard sends private codes for its Sym layer.
    explicit EvdevKeymap(bool built_in);

    // Returns 0 for keys without a meaning here.
    uint32_t translate(uint16_t code, bool pressed);

private:
    uint32_t lookup(uint16_t code) const;

    static constexpr std::size_t kCodes = 0x300;

    bool built_in_;
    bool shift_{false};
    // What each held key produced, so a release matches its press even if Shift changed in between.
    std::array<uint32_t, kCodes> held_{};
};

} // namespace platform
