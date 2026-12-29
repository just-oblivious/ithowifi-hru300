// SPDX-License-Identifier: GPL-3.0-or-later
// Our own values in the NVS partition. ithowifi uses the same partition, so nothing here erases it or touches other names.
#pragma once

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

namespace storage {

void begin();
std::optional<std::string> text(const char *key);
// When this fails or the power goes, the old value is still there. NVS in ESP-IDF 5.5.0 can't promise that for blobs.
bool setText(const char *key, const std::string &value);
std::optional<uint32_t> number(const char *key);
bool setNumber(const char *key, uint32_t value);
void remove(const char *key);
// Removes all our values but these. False when one of them is still there.
bool removeAllExcept(std::initializer_list<std::string_view> keys);

} // namespace storage
