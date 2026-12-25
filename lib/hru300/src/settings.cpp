// SPDX-License-Identifier: GPL-3.0-or-later
#include "settings.h"

#include <cmath>

namespace hru {

namespace {

using enum SettingGroup;
constexpr bool kFixed = false; // the firmware shows the setting but refuses to change it
constexpr bool kWritable = true;

constexpr SettingInfo kSettings[] = {
	{0, FanSpeeds, "low_speed", "Low speed", "rpm", kWritable,
		"Fan speed in low mode."},
	{2, FanSpeeds, "medium_demand", "Medium demand", "%", kWritable,
		"Fixed demand in medium mode. The demand of a zone doesn't change it."},
	{1, FanSpeeds, "high_speed", "High speed", "rpm", kWritable,
		"Fan speed in high mode, and the highest speed in auto."},
	{50, FanSpeeds, "low_speed_min", "Low speed, lower limit", "rpm", kWritable,
		"Lowest value for the low speed."},
	{51, FanSpeeds, "low_speed_max", "Low speed, upper limit", "rpm", kWritable,
		"Highest value for the low speed."},
	{52, FanSpeeds, "high_speed_min", "High speed, lower limit", "rpm", kWritable,
		"Lowest value for the high speed."},
	{53, FanSpeeds, "high_speed_max", "High speed, upper limit", "rpm", kWritable,
		"Highest value for the high speed, and for the fan speed override."},
	{15, FanSpeeds, "speed_as_flow", "Speed levels as flow", "", kFixed,
		"Changes the low speed, the medium demand and the high speed to flows. Its full effect is unknown."},

	{5, Temperature, "desired_temperature", "Desired indoor temperature", "°C", kWritable,
		"Above this extract temperature, the unit may cool with outside air. TDES on the display shows whole degrees."},
	{107, Temperature, "supply_offset", "Supply temperature offset", "K", kWritable,
		"How much cooler than the desired temperature the supply air may be while cooling."},
	{106, Temperature, "cooling_min_outside", "Minimum outside temperature for cooling", "°C", kWritable,
		"With colder outside air, the unit doesn't cool with it."},
	{6, Temperature, "bypass_hysteresis", "Bypass hysteresis", "K", kWritable,
		"Temperature range in which the bypass stays where it is."},
	{108, Temperature, "bypass_gain", "Bypass response", "", kWritable,
		"How far the bypass moves for each degree of difference."},
	{4, Temperature, "cooling_delay", "Delay before cooling", "h", kWritable,
		"Wait after a start or after entering heat recovery. The firmware of the fan may have swapped the two delays."},
	{3, Temperature, "heating_delay", "Delay before heat recovery", "h", kWritable,
		"Wait after leaving heat recovery."},

	{7, Frost, "frost_temperature", "Frost protection temperature", "°C", kWritable,
		"Temperature of the incoming outside air at which frost protection starts."},
	{9, Frost, "frost_delay", "Frost time before slowing down", "h", kWritable,
		"How long the frost valve may stay fully open before the fan slows down."},
	{8, Frost, "frost_delay_high", "Extra frost time at high speed", "h", kWritable,
		"Added to the frost time at high speed."},
	{10, Frost, "frost_speed_step", "Frost speed step", "rpm", kWritable,
		"How much the fan slows down in each step."},
	{29, Frost, "frost_lock_first", "Frost valve lock, new unit", "h", kFixed,
		"Run time before the frost valve may move for the first time."},
	{30, Frost, "frost_lock_start", "Frost valve lock after a start", "min", kWritable,
		"How long the frost valve stays closed after every start."},

	{34, MinimumVentilation, "occupants", "Occupants", "", kWritable,
		"Chooses the night minimum. 3 means three or more. The remotes use it too."},
	{85, MinimumVentilation, "floors", "Floors", "", kWritable,
		"Chooses between the values for one floor and for two floors. The remotes use it too."},
	{35, MinimumVentilation, "min_demand_1f", "Minimum demand, one floor", "%", kWritable,
		"Lowest demand in CO₂ control."},
	{86, MinimumVentilation, "min_demand_2f", "Minimum demand, two floors", "%", kWritable,
		"Lowest demand in CO₂ control."},
	{31, MinimumVentilation, "night_min_1f_o1_1", "Night minimum, one floor, 1 CO₂ sensor, 1 occupant", "%", kWritable,
		"Lowest demand of the sleeping zone in auto-night."},
	{32, MinimumVentilation, "night_min_1f_o1_2", "Night minimum, one floor, 1 CO₂ sensor, 2 occupants", "%", kWritable,
		"Lowest demand of the sleeping zone in auto-night."},
	{33, MinimumVentilation, "night_min_1f_o1_3", "Night minimum, one floor, 1 CO₂ sensor, 3 occupants", "%", kWritable,
		"Lowest demand of the sleeping zone in auto-night."},
	{87, MinimumVentilation, "night_min_2f_o1_1", "Night minimum, two floors, 1 CO₂ sensor, 1 occupant", "%", kWritable,
		"Lowest demand of the sleeping zone in auto-night."},
	{88, MinimumVentilation, "night_min_2f_o1_2", "Night minimum, two floors, 1 CO₂ sensor, 2 occupants", "%", kWritable,
		"Lowest demand of the sleeping zone in auto-night."},
	{89, MinimumVentilation, "night_min_2f_o1_3", "Night minimum, two floors, 1 CO₂ sensor, 3 occupants", "%", kWritable,
		"Lowest demand of the sleeping zone in auto-night."},
	{90, MinimumVentilation, "night_min_1f_o2_1", "Night minimum, one floor, 2 CO₂ sensors, 1 occupant", "%", kWritable,
		"Lowest demand of the sleeping zone in auto-night."},
	{91, MinimumVentilation, "night_min_1f_o2_2", "Night minimum, one floor, 2 CO₂ sensors, 2 occupants", "%", kWritable,
		"Lowest demand of the sleeping zone in auto-night."},
	{92, MinimumVentilation, "night_min_1f_o2_3", "Night minimum, one floor, 2 CO₂ sensors, 3 occupants", "%", kWritable,
		"Lowest demand of the sleeping zone in auto-night."},
	{93, MinimumVentilation, "night_min_2f_o2_1", "Night minimum, two floors, 2 CO₂ sensors, 1 occupant", "%", kWritable,
		"Lowest demand of the sleeping zone in auto-night."},
	{94, MinimumVentilation, "night_min_2f_o2_2", "Night minimum, two floors, 2 CO₂ sensors, 2 occupants", "%", kWritable,
		"Lowest demand of the sleeping zone in auto-night."},
	{95, MinimumVentilation, "night_min_2f_o2_3", "Night minimum, two floors, 2 CO₂ sensors, 3 occupants", "%", kWritable,
		"Lowest demand of the sleeping zone in auto-night."},

	{96, NightBoost, "night_boost", "Summer night boost", "", kWritable,
		"Switches the boost on. The other boost settings do nothing without it."},
	{99, NightBoost, "night_boost_threshold", "Boost temperature threshold", "°C", kWritable,
		"Outside temperature above which degree hours add up."},
	{98, NightBoost, "night_boost_degree_hours", "Boost degree hours", "°C·h", kWritable,
		"How warm the day must have been before the boost starts."},
	{97, NightBoost, "night_boost_max", "Boost maximum", "%", kWritable,
		"Highest demand that the boost reaches."},
	{109, NightBoost, "night_boost_ramp", "Boost increase", "%/min", kWritable,
		"How fast the boost builds up."},

	{101, AirQuality, "co2_good", "Good air quality", "ppm", kWritable,
		"CO₂ level that counts as 100 % air quality. It probably changes only what the unit reports."},
	{100, AirQuality, "co2_poor", "Poor air quality", "ppm", kWritable,
		"CO₂ level that counts as 0 % air quality. It probably changes only what the unit reports."},

	{21, Presence, "presence_demand_1", "Presence demand, phase 1", "%", kWritable,
		"Demand after someone comes in."},
	{22, Presence, "presence_demand_2", "Presence demand, phase 2", "%", kWritable,
		"Demand when someone stays longer."},
	{23, Presence, "presence_phase_time", "Time until phase 2", "s", kWritable,
		"How long someone has to be there before phase 2."},
	{19, Presence, "presence_run_on_1", "Run-on time, phase 1", "s", kWritable,
		"How long phase 1 lasts after the last movement."},
	{20, Presence, "presence_run_on_2", "Run-on time, phase 2", "s", kWritable,
		"How long phase 2 lasts after the last movement."},
	{24, Presence, "humidity_rise", "Humidity rise", "%", kWritable,
		"Rise in humidity that starts extra ventilation."},

	{54, Commissioning, "flow_living", "Living zone supply flow", "m³/h", kWritable,
		"Flow at full demand. It takes effect after a restart of the fan."},
	{55, Commissioning, "flow_sleeping", "Sleeping zone supply flow", "m³/h", kWritable,
		"Flow at full demand. It takes effect after a restart of the fan."},
	{56, Commissioning, "flow_extract", "Extract flow", "m³/h", kWritable,
		"Flow of the whole house at full demand. It takes effect after a restart of the fan."},
	{16, Commissioning, "extract_correction", "Extract flow correction", "m³/h", kWritable,
		"Added to the flow target on the extract side."},
	{18, Commissioning, "supply_correction", "Supply flow correction", "m³/h", kWritable,
		"Added to the flow target on the supply side."},
	{26, Commissioning, "supply_sensor_factor", "Supply flow sensor factor", "", kFixed,
		"Scales the measured supply flow."},
	{27, Commissioning, "extract_sensor_factor", "Extract flow sensor factor", "", kFixed,
		"Scales the measured extract flow."},
	{12, Commissioning, "commissioning_flow", "Commissioning flow", "m³/h", kFixed,
		"A new value makes the fan regulate to this flow at once."},
	{82, Commissioning, "manual_time_limit", "Time limit for manual modes", "min", kWritable,
		"Time until a remote goes back to auto."},

	{13, ValvesAndRadio, "frost_valve_closed", "Frost valve closed position", "steps", kFixed,
		"Needed to calculate the position of the frost valve."},
	{11, ValvesAndRadio, "valve_extra_steps", "Extra calibration steps", "steps", kFixed,
		"How far each valve is driven past its end at a start."},
	{83, ValvesAndRadio, "valve_speed", "Valve speed", "steps/s", kFixed,
		"Step rate of the valve motors."},
	{84, ValvesAndRadio, "valve_acceleration", "Valve acceleration", "steps/s²", kFixed,
		"Acceleration of the valve motors."},
	{102, ValvesAndRadio, "valve_error_frost", "Allowed error, frost valve", "steps", kFixed,
		"Error before a move counts as failed, and the play in the gears."},
	{103, ValvesAndRadio, "valve_error_bypass", "Allowed error, bypass", "steps", kFixed,
		"Error before a move counts as failed, and the play in the gears."},
	{104, ValvesAndRadio, "valve_error_sleeping", "Allowed error, sleeping zone valve", "steps", kFixed,
		"Error before a move counts as failed, and the play in the gears."},
	{105, ValvesAndRadio, "valve_error_living", "Allowed error, living zone valve", "steps", kFixed,
		"Error before a move counts as failed, and the play in the gears."},
	{45, ValvesAndRadio, "radio_setting", "Radio setting", "", kFixed,
		"The fan passes it to the RF bridge. Its meaning is unknown."},
};

} // namespace

std::span<const SettingInfo> settingList() { return kSettings; }

const SettingInfo *findSetting(uint8_t index) {
	for (const SettingInfo &s : kSettings)
		if (s.index == index)
			return &s;
	return nullptr;
}

const SettingInfo *findSetting(std::string_view key) {
	for (const SettingInfo &s : kSettings)
		if (key == s.key)
			return &s;
	return nullptr;
}

const char *name(SettingGroup group) {
	switch (group) {
	case FanSpeeds: return "Fan speeds";
	case Temperature: return "Temperature and bypass";
	case Frost: return "Frost protection";
	case MinimumVentilation: return "Minimum ventilation";
	case NightBoost: return "Summer night boost";
	case AirQuality: return "Air quality";
	case Presence: return "Presence and humidity sensors";
	case Commissioning: return "Commissioning";
	case ValvesAndRadio: return "Valve drive and radio";
	}
	return "";
}

bool Setting::accepts(double v) const {
	if (!known || !(v >= low && v <= high))
		return false;
	const double steps = step > 0 ? (v - low) / step : 0;
	return std::abs(steps - std::round(steps)) < 0.01;
}

} // namespace hru
