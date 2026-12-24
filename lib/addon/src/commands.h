// SPDX-License-Identifier: GPL-3.0-or-later
// Commands that arrive as messages.
#pragma once

#include <string>
#include <vector>

#include <client.h>

namespace commands {

// One member of a flat JSON object.
struct Field {
	enum class Kind : uint8_t { Number, Null, Other };
	std::string key;
	Kind kind = Kind::Other;
	double number = 0;
};

// Either values to set or items to release.
struct Overrides {
	std::vector<hru::OverrideValue> set;
	std::vector<uint8_t> release;
	uint32_t hold = hru::kDefaultHold; // seconds
};

// A number sets an override and null releases it, with the keys of the state. Empty when that worked, else what is wrong.
// The library checks the values themselves.
std::string parse(const std::vector<Field> &fields, Overrides &out);

} // namespace commands
