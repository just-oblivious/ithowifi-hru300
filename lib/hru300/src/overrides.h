// SPDX-License-Identifier: GPL-3.0-or-later
// The overrides of the fan, message class 0x4F30, as far as the firmware supports them.
#pragma once

#include "settings.h"

namespace hru {

inline constexpr uint8_t kHoldItem = 0;
inline constexpr uint32_t kMinHold = 60; // seconds
inline constexpr uint32_t kMaxHold = 3600;
inline constexpr uint32_t kDefaultHold = 600;
inline constexpr double kMinTemperature = -20, kMaxTemperature = 70;
inline constexpr double kMinSpeed = 300;
inline constexpr uint8_t kSpeedLimitSetting = 53; // the highest fan speed

enum class OverrideKind : uint8_t { Temperature, Speed, FrostValve, Valve };

struct OverrideInfo {
	uint8_t item;
	OverrideKind kind;
	const char *key;
	const char *name;
	const char *unit;
};

std::span<const OverrideInfo> overrideList();
const OverrideInfo *findOverride(uint8_t item);
bool movesValve(uint8_t item);

// The raw value for the fan, or empty when the value is out of range or when a setting that is needed is not known yet.
// Valve values are the percentage open.
std::optional<uint32_t> encodeOverride(const OverrideInfo &info, double value, const Settings &settings);
std::optional<double> decodeOverride(const OverrideInfo &info, uint32_t raw, const Settings &settings);

// Checks a raw value for the fan, wherever it came from.
bool overrideInRange(const OverrideInfo &info, uint32_t raw, const Settings &settings);

// The frost valve is closed at setting 13 and opens toward step 0.
std::optional<double> frostValveOpen(double steps, const Settings &settings);

} // namespace hru
