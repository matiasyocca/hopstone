/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include "session.h"

#include <string>

namespace model {

// Turns the end of a transfer into words for the user.
Outcome describe_result(const engine::Result& result,
                        const std::string& peer,
                        std::size_t files,
                        const std::string& home);

} // namespace model
