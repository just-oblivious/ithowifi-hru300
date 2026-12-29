// SPDX-License-Identifier: GPL-3.0-or-later
// Several settings as one text in the flash. Writing that text either works or leaves the old one as it was, so old and new
// settings never mix.
#pragma once

#include <map>
#include <string>
#include <string_view>

// The names are our own, without a = or a line break. The values can be any text.
using Record = std::map<std::string, std::string, std::less<>>;

std::string packRecord(const Record &record);
Record unpackRecord(std::string_view text);
