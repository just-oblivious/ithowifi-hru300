// SPDX-License-Identifier: GPL-3.0-or-later
// The settings of the fan, message class 0x2410. The fan reports the range and the datatype of each setting itself.
#pragma once

#include "datatype.h"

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
};

// All settings that the firmware shows, in the order of the settings screen.
std::span<const SettingInfo> settingList();

// Null for a setting that the firmware leaves out.
const SettingInfo *findSetting(uint8_t index);

// What the fan last said about a setting.
struct Setting {
	bool known = false;
	Datatype datatype;
	double value = 0;
	double low = 0;
	double high = 0;
	double step = 0;
};

using Settings = std::array<Setting, kSettingCount>;

} // namespace hru
