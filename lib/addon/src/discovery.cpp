// SPDX-License-Identifier: GPL-3.0-or-later
#include "discovery.h"

#include <cmath>
#include <cstdio>
#include <commands.h>
#include <json.h>

namespace discovery {

namespace {

constexpr uint8_t kDesiredTemperature = 5, kNightBoost = 96;

using hru::json::quoted;

enum : uint8_t {
	kDiagnostic = 1, // not one of the main values
	kHidden = 2,     // Home Assistant doesn't add it until the user switches it on
	kTotal = 4,      // only goes up, until a reset
	kText = 8,       // not a number
	kConfig = 16,    // something to set, but not one of the main controls
};

struct Sensor {
	const char *key;
	const char *name;
	const char *unit;
	const char *deviceClass;
	uint8_t flags = 0;
	int8_t decimals = -1;
	const char *more = nullptr; // more fields, in JSON
	const char *value = nullptr; // the template, if the key isn't enough
};

constexpr const char *kTemperature = "temperature", *kFlow = "volume_flow_rate", *kDuration = "duration";
constexpr const char *kCelsius = "°C", *kCubicMetres = "m³/h";

constexpr Sensor kStatus[] = {
	{"mode", "Operating mode", nullptr, "enum", kText, -1,
		R"("options":["standby","error","pairing","setup","heat_recovery","heat_recovery_balanced","frost_protection","frost_protection_reduced","cold_recovery","summer_bypass"])"},
	{"fault", "Fault code", nullptr, nullptr, kText, -1,
		R"("json_attributes_topic":"~/status","json_attributes_template":"{{ {'history': value_json.get('fault_history')} | tojson }}")",
		"{% set f = value_json.get('fault') %}{{ {0: 'none', 1: 'W01', 2: 'W02', 3: 'W03', 51: 'B01', 52: 'B02', 53: 'B03', 54: 'B04', 55: 'B05', "
		"56: 'B06', 57: 'B07', 58: 'B08', 59: 'B09', 101: 'E01'}.get(f, f) }}"},
	{"outside_temperature", "Outside sensor temperature", kCelsius, kTemperature, 0, 1},
	{"intake_temperature", "Outside air temperature", kCelsius, kTemperature, 0, 1},
	{"supply_temperature", "Supply temperature", kCelsius, kTemperature, 0, 1},
	{"extract_temperature", "Extract temperature", kCelsius, kTemperature, 0, 1},
	{"exhaust_temperature", "Exhaust temperature", kCelsius, kTemperature, 0, 1},
	{"supply_setpoint", "Supply temperature setpoint", kCelsius, kTemperature, kDiagnostic, 0},
	{"supply_flow", "Supply flow", kCubicMetres, kFlow, 0, 0},
	{"extract_flow", "Extract flow", kCubicMetres, kFlow, 0, 0},
	{"flow_setpoint", "Flow setpoint", kCubicMetres, kFlow, kDiagnostic | kHidden, 0},
	{"supply_mass_flow", "Supply mass flow", "kg/h", nullptr, kDiagnostic | kHidden, 0},
	{"extract_mass_flow", "Extract mass flow", "kg/h", nullptr, kDiagnostic | kHidden, 0},
	{"fan_speed", "Fan speed", "rpm", nullptr},
	{"fan_speed_relative", "Relative fan speed", "%", nullptr, 0, 0},
	{"fan_speed_absolute", "Absolute fan speed", "%", nullptr, 0, 0},
	{"bypass_open", "Bypass", "%", nullptr, 0, 0},
	{"frost_valve_open", "Frost valve", "%", nullptr, 0, 0},
	{"frost_hours", "Frost duration", "h", kDuration, kDiagnostic},
	{"frost_speed_reduction", "Frost speed reduction", "rpm", nullptr, kDiagnostic},
	{"frost_sample_timer", "Frost sample timer", "min", kDuration, kDiagnostic | kHidden},
	{"frost_hysteresis", "Frost hysteresis", "K", nullptr, kDiagnostic | kHidden, 1},
	{"control_hysteresis", "Control hysteresis", "K", nullptr, kDiagnostic | kHidden},
	{"cooling_timer", "Cooling timer", "h", kDuration, kDiagnostic | kHidden},
	{"heating_timer", "Heating timer", "h", kDuration, kDiagnostic | kHidden},
	{"extract_probe_heated", "Extract flow probe, heated sensor", kCelsius, kTemperature, kDiagnostic | kHidden, 1},
	{"supply_probe_heated", "Supply flow probe, heated sensor", kCelsius, kTemperature, kDiagnostic | kHidden, 1},
	{"run_time", "Run time", "h", kDuration, kDiagnostic | kTotal},
	{"lifespan", "Lifespan", "h", kDuration, kDiagnostic | kHidden | kTotal},
	{"filter_days", "Filter days", "d", kDuration},
	{"filter_cleanings", "Filter cleanings", nullptr, nullptr, kDiagnostic | kTotal},
	{"fault_count_b01", "Fault count B01", nullptr, nullptr, kDiagnostic | kHidden | kTotal, -1, nullptr, "{{ (value_json.get('fault_counts') or [none] * 6)[0] }}"},
	{"fault_count_b02", "Fault count B02", nullptr, nullptr, kDiagnostic | kHidden | kTotal, -1, nullptr, "{{ (value_json.get('fault_counts') or [none] * 6)[1] }}"},
	{"fault_count_b03", "Fault count B03", nullptr, nullptr, kDiagnostic | kHidden | kTotal, -1, nullptr, "{{ (value_json.get('fault_counts') or [none] * 6)[2] }}"},
	{"fault_count_b04", "Fault count B04", nullptr, nullptr, kDiagnostic | kHidden | kTotal, -1, nullptr, "{{ (value_json.get('fault_counts') or [none] * 6)[3] }}"},
	{"fault_count_b05", "Fault count B05", nullptr, nullptr, kDiagnostic | kHidden | kTotal, -1, nullptr, "{{ (value_json.get('fault_counts') or [none] * 6)[4] }}"},
	{"fault_count_e01", "Fault count E01", nullptr, nullptr, kDiagnostic | kHidden | kTotal, -1, nullptr, "{{ (value_json.get('fault_counts') or [none] * 6)[5] }}"},
	{"display", "Display", nullptr, nullptr, kDiagnostic | kHidden | kText, -1,
		R"("json_attributes_topic":"~/status","json_attributes_template":"{{ (value_json.get('display') or {}) | tojson }}")",
		"{{ (value_json.get('display') or {}).get('text') }}"},
};
// Only with a sensor for them.
constexpr Sensor kHumidity = {"humidity", "Highest humidity", "%", "humidity", 0, 0};
constexpr Sensor kCo2 = {"co2", "Highest CO₂", "ppm", "carbon_dioxide"};

constexpr Sensor kZoneMode = {"mode", "mode", nullptr, "enum", kText, -1, R"("options":["low","medium","high","auto","auto_night","timer"])"};
constexpr Sensor kZone[] = {
	{"demand", "demand", "%", nullptr},
	{"timer", "timer", "min", kDuration},
	{"source", "last change by", nullptr, "enum", kDiagnostic | kText, -1, R"("options":["addon","remote"])"},
};
constexpr Sensor kZoneCo2 = {"co2", "CO₂", "ppm", "carbon_dioxide"};
constexpr Sensor kZoneValve = {"valve_open", "valve", "%", nullptr, kDiagnostic, 0};

struct Writer {
	const AddOn &addOn;
	const std::function<void(const std::string &, const std::string &)> &publish;

	std::string entity(const std::string &key) const { return "hru300_" + addOn.id + "_" + key; }

	std::string device() const {
		std::string out = "{\"identifiers\":[" + quoted("hru300_" + addOn.id) + "],\"name\":\"HRU 300\",\"manufacturer\":\"Itho Daalderop\",\"model\":\"HRU ECO 300\"";
		out += ",\"sw_version\":" + quoted(addOn.version);
		if (!addOn.address.empty())
			out += ",\"configuration_url\":" + quoted("http://" + addOn.address);
		return out + "}";
	}

	// A remote or a sensor of the unit is a device of its own.
	std::string remote(const std::string &id, const std::string &name) const {
		return "{\"identifiers\":[" + quoted("hru300_" + addOn.id + "_" + id) + "],\"name\":" + quoted(name) +
			",\"manufacturer\":\"Itho Daalderop\",\"via_device\":" + quoted("hru300_" + addOn.id) + "}";
	}

	std::string topic(const char *component, const std::string &key) const {
		return addOn.prefix + "/" + component + "/hru300_" + addOn.id + "/" + key + "/config";
	}

	void send(const char *component, const std::string &key, const std::string &fields, const std::string &deviceJson) const {
		std::string out = "{\"~\":" + quoted(addOn.base) + ",\"unique_id\":" + quoted(entity(key)) + ",\"availability_topic\":\"~/availability\"," + fields;
		out += ",\"device\":" + deviceJson + ",\"origin\":{\"name\":\"ithowifi-hru300\",\"sw\":" + quoted(addOn.version) + "}}";
		publish(topic(component, key), out);
	}

	void sensor(const Sensor &s, const std::string &topic, const std::string &key, const std::string &name, const std::string &deviceJson,
			const std::string &value = "") const {
		std::string out = "\"name\":" + quoted(name) + ",\"state_topic\":" + quoted("~/" + topic);
		out += ",\"value_template\":" + quoted(!value.empty() ? value : s.value ? s.value : std::string("{{ value_json.get('") + s.key + "') }}");
		if (s.unit)
			out += ",\"unit_of_measurement\":" + quoted(s.unit);
		if (s.deviceClass)
			out += ",\"device_class\":" + quoted(s.deviceClass);
		if (!(s.flags & kText))
			out += std::string(",\"state_class\":") + (s.flags & kTotal ? "\"total_increasing\"" : "\"measurement\"");
		if (s.decimals >= 0)
			out += ",\"suggested_display_precision\":" + std::to_string(s.decimals);
		out += category(s.flags);
		if (s.more)
			out += std::string(",") + s.more;
		send("sensor", key, out, deviceJson);
	}

	void binary(const char *key, const char *name, const char *deviceClass, uint8_t flags, const std::string &topic, const char *value) const {
		std::string out = "\"name\":" + quoted(name) + ",\"state_topic\":" + quoted("~/" + topic) + ",\"value_template\":" + quoted(value);
		if (deviceClass)
			out += ",\"device_class\":" + quoted(deviceClass);
		send("binary_sensor", key, out + category(flags), device());
	}

	// Entities for overrides and settings only exist when the user has allowed those.
	void guarded(const char *component, const std::string &key, const std::string &name, const std::string &topicName, const std::string &fields, uint8_t flags) const {
		if (addOn.control)
			control(component, key, name, topicName, fields, flags);
		else
			publish(topic(component, key), "");
	}

	// An entity that changes the unit.
	void control(const char *component, const std::string &key, const std::string &name, const std::string &topicName, const std::string &fields, uint8_t flags) const {
		send(component, key, "\"name\":" + quoted(name) + ",\"command_topic\":" + quoted("~/" + topicName + "/set") +
			(flags & kConfig ? ",\"entity_category\":\"config\"" : "") + (flags & kHidden ? ",\"enabled_by_default\":false," : ",") + fields, device());
	}

	static std::string category(uint8_t flags) {
		std::string out;
		if (flags & kDiagnostic)
			out += ",\"entity_category\":\"diagnostic\"";
		if (flags & kHidden)
			out += ",\"enabled_by_default\":false";
		return out;
	}
};

void zones(const hru::State &state, const Writer &w) {
	constexpr struct {
		uint8_t node;
		const char *key, *name;
	} list[] = {{hru::node::kHouse, "house", "House"}, {hru::node::kLiving, "living", "Living zone"}, {hru::node::kSleeping, "sleeping", "Sleeping zone"}};
	for (const auto &z : list) {
		const hru::Zone &zone = state.zone(z.node);
		const std::string device = w.device();
		const auto add = [&](const Sensor &s) {
			w.sensor(s, std::string("zone/") + z.key, std::string(z.key) + "_" + s.key, std::string(z.name) + " " + s.name, device);
		};
		add(kZoneMode);
		for (const Sensor &s : kZone)
			add(s);
		if (zone.co2)
			add(kZoneCo2);
		if (zone.valveOpen)
			add(kZoneValve);

		const std::string topic = std::string("zone/") + z.key, state = "\"state_topic\":" + quoted("~/" + topic);
		std::string modes;
		for (const hru::ModeCode mode : commands::modesOf(z.node))
			modes += (modes.empty() ? "" : ",") + quoted(key(mode));
		// The state can also be a mode that nobody can choose, such as timer.
		w.control("select", std::string(z.key) + "_mode", std::string(z.name) + " mode", topic, state + ",\"options\":[" + modes + "],\"value_template\":" +
			quoted("{% set m = value_json.get('mode') %}{{ m if m in [" + modes + "] else none }}") + ",\"command_template\":" + quoted("{\"mode\": \"{{ value }}\"}"), 0);
		w.control("number", std::string(z.key) + "_demand", std::string(z.name) + " demand", topic, state +
			",\"value_template\":\"{{ value_json.get('demand') }}\",\"min\":0,\"max\":100,\"step\":1,\"unit_of_measurement\":\"%\",\"command_template\":" +
			quoted("{\"demand\": {{ value }}}"), 0);
		for (const char *minutes : {"10", "20", "30"})
			w.control("button", std::string(z.key) + "_timer_" + minutes, std::string(z.name) + " timer " + minutes + " min", topic,
				"\"payload_press\":" + quoted(std::string("{\"timer\": ") + minutes + "}"), kHidden);
	}
}

void remotes(const hru::State &state, const Writer &w) {
	for (const hru::Remote &r : state.remotes) {
		if (!r.rfId)
			continue;
		char id[16];
		snprintf(id, sizeof id, "%08X", static_cast<unsigned>(r.rfId));
		const std::string device = w.remote(id, (r.name.empty() ? "Remote" : r.name) + " " + id);
		const auto add = [&](const Sensor &s) {
			w.sensor(s, "remotes", std::string("remote_") + id + "_" + s.key, s.name, device,
				std::string("{{ value_json | selectattr('rf_id', 'eq', '") + id + "') | map(attribute='" + s.key + "') | first | default(none) }}");
		};
		// Not every device reports each of these.
		if (r.lastHeard)
			add({"last_heard", "Last heard", "s", kDuration, kDiagnostic});
		if (r.signal)
			add({"signal", "Signal strength", "dBm", "signal_strength", kDiagnostic});
		if (r.co2)
			add({"co2", "CO₂", "ppm", "carbon_dioxide"});
		if (r.demand)
			add({"demand", "Demand", "%", nullptr});
	}
}

void overrides(const hru::State &state, const Writer &w) {
	using hru::OverrideKind;
	for (const hru::OverrideInfo &o : hru::overrideList()) {
		std::string range;
		switch (o.kind) {
		case OverrideKind::Temperature: range = "\"min\":" + std::to_string(std::lround(hru::kMinTemperature)) + ",\"max\":" + std::to_string(std::lround(hru::kMaxTemperature)) + ",\"step\":0.1,\"device_class\":\"temperature\""; break;
		case OverrideKind::Speed:
			if (!state.settings[hru::kSpeedLimitSetting].known)
				continue;
			range = "\"min\":" + std::to_string(std::lround(hru::kMinSpeed)) + ",\"max\":" + std::to_string(std::lround(state.settings[hru::kSpeedLimitSetting].value)) + ",\"step\":1";
			break;
		case OverrideKind::FrostValve:
		case OverrideKind::Valve: range = "\"min\":0,\"max\":100,\"step\":1"; break;
		}
		const std::string key = o.key;
		std::string name = o.name;
		if (name[1] >= 'a')
			name[0] = static_cast<char>(name[0] - 'A' + 'a');
		w.guarded("number", "override_" + key, "Override " + name, "overrides",
			"\"state_topic\":\"~/overrides\",\"value_template\":" + quoted("{% set v = (value_json.get('" + key + "') or {}).get('value') %}{{ v if v is none else v | round(1) }}") +
			",\"command_template\":" + quoted("{\"" + key + "\": {{ value }}}") + ",\"mode\":\"box\",\"unit_of_measurement\":" + quoted(o.unit) + "," + range, kConfig | kHidden);
	}
	w.guarded("button", "release_overrides", "Release overrides", "overrides", "\"payload_press\":\"release\"", kConfig);
}

// Home Assistant hides them at first, except the one that people change now and then.
void settings(const hru::State &state, const Writer &w) {
	for (const hru::SettingInfo &info : hru::settingList()) {
		const hru::Setting &s = state.settings[info.index];
		if (!info.writable || !s.known)
			continue;
		const std::string key = info.key, value = "(value_json.get('" + key + "') or {}).get('value')";
		const uint8_t flags = kConfig | (info.index == kDesiredTemperature ? 0 : kHidden);
		const std::string from = "\"state_topic\":\"~/settings\",\"value_template\":";
		if (info.index == kNightBoost) {
			w.guarded("switch", "setting_" + key, info.name, "settings", from + quoted("{% set v = " + value + " %}{{ none if v is none else 'ON' if v else 'OFF' }}") +
				",\"payload_on\":" + quoted("{\"" + key + "\": 1}") + ",\"payload_off\":" + quoted("{\"" + key + "\": 0}") +
				",\"state_on\":\"ON\",\"state_off\":\"OFF\"", flags);
			continue;
		}
		char range[90];
		snprintf(range, sizeof range, "\"min\":%g,\"max\":%g,\"step\":%g", s.low, s.high, s.step);
		w.guarded("number", "setting_" + key, info.name, "settings", from + quoted("{{ " + value + " }}") + ",\"command_template\":" +
			quoted("{\"" + key + "\": {{ value }}}") + ",\"mode\":\"box\"," + (*info.unit ? "\"unit_of_measurement\":" + quoted(info.unit) + "," : "") + range, flags);
	}
}

} // namespace

void forEach(const hru::State &state, const AddOn &addOn, const std::function<void(const std::string &, const std::string &)> &publish) {
	if (!state.device || !state.device->isSupported())
		return;
	const Writer w{addOn, publish};
	if (state.status) {
		const std::string device = w.device();
		for (const Sensor &s : kStatus)
			w.sensor(s, "status", s.key, s.name, device);
		if (state.status->humidity)
			w.sensor(kHumidity, "status", kHumidity.key, kHumidity.name, device);
		if (state.status->co2)
			w.sensor(kCo2, "status", kCo2.key, kCo2.name, device);
		w.binary("problem", "Fault", "problem", 0, "status", "{% set f = value_json.get('fault') %}{{ none if f is none else 'ON' if f > 2 else 'OFF' }}");
		w.control("button", "filter_cleaned", "Filter cleaned", "filter", "\"payload_press\":\"cleaned\"", kConfig);
		w.control("button", "filter_replaced", "Filter replaced", "filter", "\"payload_press\":\"replaced\"", kConfig);
		w.control("button", "clear_fault_counts", "Clear fault counts", "faults", "\"payload_press\":\"clear_counters\"", kConfig | kHidden);
		w.control("button", "clear_fault_history", "Clear fault history", "faults", "\"payload_press\":\"clear_history\"", kConfig | kHidden);
		w.binary("filter", "Filter warning", "problem", 0, "status", "{% set f = value_json.get('fault') %}{{ none if f is none else 'ON' if f in (1, 2) else 'OFF' }}");
		w.binary("adjusting", "Busy adjusting", nullptr, kDiagnostic | kHidden, "status", "{{ {true: 'ON', false: 'OFF'}.get(value_json.get('adjusting')) }}");
	}
	if (state.duoZone)
		zones(state, w);
	if (state.holdTime) {
		w.sensor({"hold_time", "Override time left", "s", kDuration, kDiagnostic}, "overrides", "hold_time", "Override time left", w.device());
		overrides(state, w);
	}
	settings(state, w);
	remotes(state, w);
}

} // namespace discovery
