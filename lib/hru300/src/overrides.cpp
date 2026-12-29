// SPDX-License-Identifier: GPL-3.0-or-later
#include "overrides.h"

#include <algorithm>
#include <cmath>

namespace hru {

namespace {

using enum OverrideKind;

constexpr OverrideInfo kOverrides[] = {
	{1, Temperature, "extract_temperature", "Extract temperature", "°C"},
	{2, Temperature, "outside_temperature", "Outside sensor temperature", "°C"},
	{3, Temperature, "supply_temperature", "Supply temperature", "°C"},
	{5, Temperature, "intake_temperature", "Outside air temperature", "°C"},
	{6, Temperature, "supply_probe_heated", "Supply flow probe, heated sensor", "°C"},
	{7, Temperature, "exhaust_temperature", "Exhaust temperature", "°C"},
	{8, Temperature, "extract_probe_heated", "Extract flow probe, heated sensor", "°C"},
	{13, Speed, "fan_speed", "Fan speed", "rpm"},
	{17, FrostValve, "frost_valve_open", "Frost valve", "%"},
	{18, Valve, "bypass_open", "Bypass", "%"},
	{19, Valve, "sleeping_valve_open", "Sleeping zone valve", "%"},
	{20, Valve, "living_valve_open", "Living zone valve", "%"},
};

constexpr Datatype kTemperature{0x91};
constexpr uint32_t kFullTravel = 200; // valves, in half percent
constexpr double kFrostSteps = 1900;  // the frost valve's full travel
constexpr size_t kFrostClosed = 13;

} // namespace

std::span<const OverrideInfo> overrideList() { return kOverrides; }

const OverrideInfo *findOverride(uint8_t item) {
	for (const OverrideInfo &o : kOverrides)
		if (o.item == item)
			return &o;
	return nullptr;
}

bool movesValve(uint8_t item) {
	const OverrideInfo *info = findOverride(item);
	return info && (info->kind == OverrideKind::FrostValve || info->kind == OverrideKind::Valve);
}

std::optional<double> frostValveOpen(double steps, const Settings &settings) {
	const Setting &closed = settings[kFrostClosed];
	if (!closed.known || closed.value <= 0)
		return std::nullopt;
	return std::clamp((closed.value - steps) * 100 / closed.value, 0.0, 100.0);
}

std::optional<uint32_t> encodeOverride(const OverrideInfo &info, double value, const Settings &settings) {
	if (!std::isfinite(value))
		return std::nullopt;
	std::optional<uint32_t> raw;
	switch (info.kind) {
	case Temperature:
		raw = kTemperature.encode(value);
		break;
	case Speed:
		raw = value >= 0 && value <= 0xFFFF ? std::optional<uint32_t>(std::lround(value)) : std::nullopt;
		break;
	case FrostValve:
		if (value >= 0 && value <= 100 && settings[kFrostClosed].known)
			raw = std::lround(settings[kFrostClosed].value * (100 - value) / 100 * kFullTravel / kFrostSteps);
		break;
	case Valve:
		if (value >= 0 && value <= 100)
			raw = std::lround(kFullTravel - 2 * value);
		break;
	}
	return raw && overrideInRange(info, *raw, settings) ? raw : std::nullopt;
}

std::optional<double> decodeOverride(const OverrideInfo &info, uint32_t raw, const Settings &settings) {
	switch (info.kind) {
	case Temperature: return kTemperature.decode(raw);
	case Speed: return raw;
	case FrostValve: return frostValveOpen(raw * kFrostSteps / kFullTravel, settings);
	case Valve: return 100 - raw / 2.0;
	}
	return std::nullopt;
}

bool overrideInRange(const OverrideInfo &info, uint32_t raw, const Settings &settings) {
	switch (info.kind) {
	case Temperature: {
		const double t = kTemperature.decode(raw);
		return raw <= 0xFFFF && t >= kMinTemperature && t <= kMaxTemperature;
	}
	case Speed: return raw >= kMinSpeed && settings[kSpeedLimitSetting].known && raw <= settings[kSpeedLimitSetting].value;
	case FrostValve:
	case Valve: return raw <= kFullTravel;
	}
	return false;
}

} // namespace hru
