// SPDX-License-Identifier: GPL-3.0-or-later
// Keeps the latest log lines in RAM, for the web page.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace eventlog {

void begin();

// The lines after a number. It moves that number to the end.
std::vector<std::string> since(uint32_t &number);

} // namespace eventlog
