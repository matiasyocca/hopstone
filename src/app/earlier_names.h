/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <string>

namespace app {

// The app was called Vecino, and quickshare-zero before that, and kept its files in folders with
// those names. These copy the newest earlier file into place when the app has none of its own yet.
// They never change or remove an earlier file, and never overwrite one. Both return the file they
// copied, or an empty string.

// Expects .../hopstone/hopstone.conf.
std::string carry_over_settings(const std::string& config_path);
// Expects .../hopstone/engine.log. Brings the older, rotated log along.
std::string carry_over_log(const std::string& log_path);

} // namespace app
