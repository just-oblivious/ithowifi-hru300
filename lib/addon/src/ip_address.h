// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

// Reads an IPv4 address of four decimal numbers. lwIP also takes fewer numbers, and reads one that starts with 0 as octal,
// so it would turn a mistyped address into another one.
std::optional<std::array<uint8_t, 4>> parseIpAddress(std::string_view text);
