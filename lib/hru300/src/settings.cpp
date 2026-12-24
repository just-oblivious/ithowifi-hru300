// SPDX-License-Identifier: GPL-3.0-or-later
#include "settings.h"

namespace hru {

namespace {

using enum SettingGroup;
constexpr bool kFixed = false; // the firmware shows the setting but refuses to change it
constexpr bool kWritable = true;

constexpr SettingInfo kSettings[] = {
	{0, FanSpeeds, "low_speed", "Low speed", "rpm", kWritable},
	{2, FanSpeeds, "medium_demand", "Medium demand", "%", kWritable},
	{1, FanSpeeds, "high_speed", "High speed", "rpm", kWritable},
	{50, FanSpeeds, "low_speed_min", "Low speed, lower limit", "rpm", kWritable},
	{51, FanSpeeds, "low_speed_max", "Low speed, upper limit", "rpm", kWritable},
	{52, FanSpeeds, "high_speed_min", "High speed, lower limit", "rpm", kWritable},
	{53, FanSpeeds, "high_speed_max", "High speed, upper limit", "rpm", kWritable},
	{15, FanSpeeds, "speed_as_flow", "Speed levels as flow", "", kFixed},

	{5, Temperature, "desired_temperature", "Desired indoor temperature", "°C", kWritable},
	{107, Temperature, "supply_offset", "Supply temperature offset", "K", kWritable},
	{106, Temperature, "cooling_min_outside", "Minimum outside temperature for cooling", "°C", kWritable},
	{6, Temperature, "bypass_hysteresis", "Bypass hysteresis", "K", kWritable},
	{108, Temperature, "bypass_gain", "Bypass response", "", kWritable},
	{4, Temperature, "cooling_delay", "Delay before cooling", "h", kWritable},
	{3, Temperature, "heating_delay", "Delay before heat recovery", "h", kWritable},

	{7, Frost, "frost_temperature", "Frost protection temperature", "°C", kWritable},
	{9, Frost, "frost_delay", "Frost time before slowing down", "h", kWritable},
	{8, Frost, "frost_delay_high", "Extra frost time at high speed", "h", kWritable},
	{10, Frost, "frost_speed_step", "Frost speed step", "rpm", kWritable},
	{29, Frost, "frost_lock_first", "Frost valve lock, new unit", "h", kFixed},
	{30, Frost, "frost_lock_start", "Frost valve lock after a start", "min", kWritable},

	{34, MinimumVentilation, "occupants", "Occupants", "", kWritable},
	{85, MinimumVentilation, "floors", "Floors", "", kWritable},
	{35, MinimumVentilation, "min_demand_1f", "Minimum demand, one floor", "%", kWritable},
	{86, MinimumVentilation, "min_demand_2f", "Minimum demand, two floors", "%", kWritable},
	{31, MinimumVentilation, "night_min_1f_o1_1", "Night minimum, one floor, Optima 1, 1 occupant", "%", kWritable},
	{32, MinimumVentilation, "night_min_1f_o1_2", "Night minimum, one floor, Optima 1, 2 occupants", "%", kWritable},
	{33, MinimumVentilation, "night_min_1f_o1_3", "Night minimum, one floor, Optima 1, 3 occupants", "%", kWritable},
	{87, MinimumVentilation, "night_min_2f_o1_1", "Night minimum, two floors, Optima 1, 1 occupant", "%", kWritable},
	{88, MinimumVentilation, "night_min_2f_o1_2", "Night minimum, two floors, Optima 1, 2 occupants", "%", kWritable},
	{89, MinimumVentilation, "night_min_2f_o1_3", "Night minimum, two floors, Optima 1, 3 occupants", "%", kWritable},
	{90, MinimumVentilation, "night_min_1f_o2_1", "Night minimum, one floor, Optima 2, 1 occupant", "%", kWritable},
	{91, MinimumVentilation, "night_min_1f_o2_2", "Night minimum, one floor, Optima 2, 2 occupants", "%", kWritable},
	{92, MinimumVentilation, "night_min_1f_o2_3", "Night minimum, one floor, Optima 2, 3 occupants", "%", kWritable},
	{93, MinimumVentilation, "night_min_2f_o2_1", "Night minimum, two floors, Optima 2, 1 occupant", "%", kWritable},
	{94, MinimumVentilation, "night_min_2f_o2_2", "Night minimum, two floors, Optima 2, 2 occupants", "%", kWritable},
	{95, MinimumVentilation, "night_min_2f_o2_3", "Night minimum, two floors, Optima 2, 3 occupants", "%", kWritable},

	{96, NightBoost, "night_boost", "Summer night boost", "", kWritable},
	{99, NightBoost, "night_boost_threshold", "Boost temperature threshold", "°C", kWritable},
	{98, NightBoost, "night_boost_degree_hours", "Boost degree hours", "°C·h", kWritable},
	{97, NightBoost, "night_boost_max", "Boost maximum", "%", kWritable},
	{109, NightBoost, "night_boost_ramp", "Boost increase", "%/min", kWritable},

	{101, AirQuality, "co2_good", "Good air quality", "ppm", kWritable},
	{100, AirQuality, "co2_poor", "Poor air quality", "ppm", kWritable},

	{21, Presence, "presence_demand_1", "Presence demand, phase 1", "%", kWritable},
	{22, Presence, "presence_demand_2", "Presence demand, phase 2", "%", kWritable},
	{23, Presence, "presence_phase_time", "Time until phase 2", "s", kWritable},
	{19, Presence, "presence_run_on_1", "Run-on time, phase 1", "s", kWritable},
	{20, Presence, "presence_run_on_2", "Run-on time, phase 2", "s", kWritable},
	{24, Presence, "humidity_rise", "Humidity rise", "%", kWritable},

	{54, Commissioning, "flow_living", "Living zone supply flow", "m³/h", kWritable},
	{55, Commissioning, "flow_sleeping", "Sleeping zone supply flow", "m³/h", kWritable},
	{56, Commissioning, "flow_extract", "Extract flow", "m³/h", kWritable},
	{16, Commissioning, "extract_correction", "Extract flow correction", "m³/h", kWritable},
	{18, Commissioning, "supply_correction", "Supply flow correction", "m³/h", kWritable},
	{26, Commissioning, "supply_sensor_factor", "Supply flow sensor factor", "", kFixed},
	{27, Commissioning, "extract_sensor_factor", "Extract flow sensor factor", "", kFixed},
	{12, Commissioning, "commissioning_flow", "Commissioning flow", "m³/h", kFixed},
	{82, Commissioning, "manual_time_limit", "Time limit for manual modes", "min", kWritable},

	{13, ValvesAndRadio, "frost_valve_closed", "Frost valve closed position", "steps", kFixed},
	{11, ValvesAndRadio, "valve_extra_steps", "Extra calibration steps", "steps", kFixed},
	{83, ValvesAndRadio, "valve_speed", "Valve speed", "steps/s", kFixed},
	{84, ValvesAndRadio, "valve_acceleration", "Valve acceleration", "steps/s²", kFixed},
	{102, ValvesAndRadio, "valve_error_frost", "Allowed error, frost valve", "steps", kFixed},
	{103, ValvesAndRadio, "valve_error_bypass", "Allowed error, bypass", "steps", kFixed},
	{104, ValvesAndRadio, "valve_error_sleeping", "Allowed error, sleeping zone valve", "steps", kFixed},
	{105, ValvesAndRadio, "valve_error_living", "Allowed error, living zone valve", "steps", kFixed},
	{45, ValvesAndRadio, "radio_setting", "Radio setting", "", kFixed},
};

} // namespace

std::span<const SettingInfo> settingList() { return kSettings; }

const SettingInfo *findSetting(uint8_t index) {
	for (const SettingInfo &s : kSettings)
		if (s.index == index)
			return &s;
	return nullptr;
}

} // namespace hru
