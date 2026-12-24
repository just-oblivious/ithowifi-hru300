// SPDX-License-Identifier: GPL-3.0-or-later
// Our own values in the NVS partition. ithowifi uses the same partition, so nothing here erases it or touches other names.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace storage {

void begin();
std::optional<std::string> text(const char *key);
bool setText(const char *key, const std::string &value);
std::optional<uint32_t> number(const char *key);
bool setNumber(const char *key, uint32_t value);
void remove(const char *key);

} // namespace storage
