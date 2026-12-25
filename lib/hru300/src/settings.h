// SPDX-License-Identifier: GPL-3.0-or-later
// The settings of the fan, message class 0x2410. The fan reports the range and the datatype of each setting itself.
#pragma once

#include "datatype.h"

#include <string_view>

namespace hru {

inline constexpr size_t kSettingCount = 110;

enum class SettingGroup : uint8_t {
	FanSpeeds,
	Temperature,
	Frost,
	MinimumVentilation,
	NightBoost,
	AirQuality,
	Presence,
	Commissioning,
	ValvesAndRadio,
};

struct SettingInfo {
	uint8_t index;
	SettingGroup group;
	const char *key;
	const char *name;
	const char *unit;
	bool writable;
	const char *effect; // what it influences
};

inline constexpr uint8_t kDesiredTemperature = 5;
// The settings below this one have the same index in every version of the fan's firmware. Version 10 has a new setting here,
// so the index of all later ones differs by one from the older versions.
inline constexpr uint8_t kFirstVersionedSetting = 30;

// All settings that the firmware shows, in the order of the settings screen.
std::span<const SettingInfo> settingList();

// Null for a setting that the firmware leaves out.
const SettingInfo *findSetting(uint8_t index);
const SettingInfo *findSetting(std::string_view key);

const char *name(SettingGroup group);

// What the fan last said about a setting.
struct Setting {
	bool known = false;
	Datatype datatype;
	double value = 0;
	double low = 0;
	double high = 0;
	double step = 0;

	// The fan stores most values without a check. This one is within the range, and on a step.
	bool accepts(double v) const;
};

using Settings = std::array<Setting, kSettingCount>;

} // namespace hru
