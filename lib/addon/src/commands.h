// SPDX-License-Identifier: GPL-3.0-or-later
// Commands that arrive as messages.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include <client.h>

namespace commands {

// One member of a flat JSON object.
struct Field {
	enum class Kind : uint8_t { Number, Null, Text, Other };
	std::string key;
	Kind kind = Kind::Other;
	double number = 0;
	std::string text = {};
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

// A mode, a demand, or both, or a timer.
struct Zone {
	std::optional<hru::ModeCode> mode;
	std::optional<uint8_t> timer; // minutes
	bool changesDemand = false;
	std::optional<uint8_t> demand; // empty: end the demand of the add-on
};

std::string parse(const std::vector<Field> &fields, uint8_t node, bool duoZone, Zone &out);

// One setting. Its range comes from the fan.
struct SettingWrite {
	uint8_t index = 0;
	double value = 0;
};

std::string parse(const std::vector<Field> &fields, const hru::Settings &settings, SettingWrite &out);

// From the name of a zone in topics.
std::optional<uint8_t> findZone(std::string_view name);

// The modes that a zone takes, a timer not included.
std::span<const hru::ModeCode> modesOf(uint8_t node, bool duoZone);

} // namespace commands
