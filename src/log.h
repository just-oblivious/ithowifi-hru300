// SPDX-License-Identifier: GPL-3.0-or-later
// Keeps the latest log lines in RAM, for the web page.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace eventlog {

void begin();

// At most `limit` lines after a number. It moves that number past them.
std::vector<std::string> since(uint32_t &number, size_t limit);

} // namespace eventlog
