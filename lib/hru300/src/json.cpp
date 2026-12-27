// SPDX-License-Identifier: GPL-3.0-or-later
#include "json.h"

#include <cmath>
#include <cstdio>

namespace hru::json {

namespace {

std::string number(double value) {
	if (!std::isfinite(value))
		return "null";
	char text[32];
	snprintf(text, sizeof text, "%.6g", value);
	return text;
}

class Object {
public:
	Object &raw(const char *key, const std::string &value) {
		text_ += text_.size() > 1 ? ",\"" : "\"";
		text_ += key;
		text_ += "\":";
		text_ += value;
		return *this;
	}
	Object &add(const char *key, double value) { return raw(key, number(value)); }
	Object &flag(const char *key, bool value) { return raw(key, value ? "true" : "false"); }
	Object &text(const char *key, const char *value) { return raw(key, value ? quoted(value) : "null"); }
	template <class T> Object &maybe(const char *key, const std::optional<T> &value) {
		return raw(key, value ? number(static_cast<double>(*value)) : "null");
	}
	std::string done() const { return text_ + "}"; }

private:
	std::string text_ = "{";
};

template <class List, class Item> std::string array(const List &list, Item item) {
	std::string out = "[";
	for (const auto &x : list) {
		if (out.size() > 1)
			out += ',';
		out += item(x);
	}
	return out + "]";
}

template <size_t N> const char *pick(const char *const (&names)[N], size_t index) {
	return index < N ? names[index] : "off";
}

constexpr const char *kColours[] = {"white", "red", "yellow", "blue", "green"};
constexpr const char *kPatterns[] = {"off", "steady", "slow_blink", "flash", "fast_blink"};
constexpr const char *kIconStates[] = {"off", "on", "blinking"};

std::string display(const DisplayContent &d) {
	Object icons;
	for (size_t i = 0; i < DisplayContent::kIcons; i++)
		icons.text(DisplayContent::iconKey(i), pick(kIconStates, static_cast<size_t>(d.icons[i])));
	return Object()
		.raw("icons", icons.done())
		.text("led_colour", pick(kColours, d.ledColour))
		.text("led_pattern", pick(kPatterns, d.ledPattern))
		.add("value", d.value)
		.text("text", d.text.data())
		.done();
}

// The number of bytes of the first character, which isn't ASCII. 0 when it isn't valid UTF-8.
size_t characterSize(std::string_view text) {
	const auto byte = [&](size_t i) { return static_cast<uint8_t>(text[i]); };
	const uint8_t first = byte(0);
	const size_t size = first >= 0xC2 && first <= 0xDF ? 2 : first >= 0xE0 && first <= 0xEF ? 3 : first >= 0xF0 && first <= 0xF4 ? 4 : 0;
	if (!size || text.size() < size)
		return 0;
	for (size_t i = 1; i < size; i++)
		if ((byte(i) & 0xC0) != 0x80)
			return 0;
	const uint8_t second = byte(1);
	const bool tooLong = (first == 0xE0 && second < 0xA0) || (first == 0xF0 && second < 0x90);
	const bool noCharacter = (first == 0xED && second > 0x9F) || (first == 0xF4 && second > 0x8F); // reserved for UTF-16, or too high
	return tooLong || noCharacter ? 0 : size;
}

} // namespace

std::string quoted(std::string_view text) {
	std::string out = "\"";
	for (size_t i = 0; i < text.size(); i++) {
		const char c = text[i];
		if (static_cast<unsigned char>(c) >= 0x80) {
			const size_t size = characterSize(text.substr(i));
			out += size ? text.substr(i, size) : "\xEF\xBF\xBD"; // U+FFFD
			i += size ? size - 1 : 0;
		} else if (c == '"' || c == '\\') {
			out += '\\';
			out += c;
		} else if (static_cast<unsigned char>(c) < 0x20) {
			char code[8];
			snprintf(code, sizeof code, "\\u%04x", static_cast<unsigned>(c));
			out += code;
		} else {
			out += c;
		}
	}
	return out + "\"";
}

std::string device(const State &s) {
	Object o;
	if (s.device)
		o.text("type", s.device->isHru300() ? "HRU ECO 300" : "unknown")
			.add("hardware", s.device->hardware)
			.add("firmware", s.device->firmware)
			.flag("supported", s.device->isSupported())
			.flag("tested", s.device->isTested());
	o.flag("duo_zone", s.duoZone).flag("setup", s.inSetup()).flag("bridge_answers", !s.bridgeSilent);
	o.raw("live_valves", s.liveValves ? (*s.liveValves ? "true" : "false") : "null");
	return o.done();
}

std::string status(const State &s) {
	Object o;
	if (s.status) {
		const Status &x = *s.status;
		o.add("fault", x.fault).text("mode", key(s.pairing ? OperatingMode::Pairing : x.mode)); // the fan doesn't always tell it
		o.maybe("outside_temperature", x.outsideTemperature).maybe("intake_temperature", x.intakeTemperature);
		o.add("supply_flow", x.supplyFlow).maybe("supply_temperature", x.supplyTemperature);
		o.maybe("extract_temperature", x.extractTemperature).maybe("exhaust_temperature", x.exhaustTemperature);
		o.add("extract_flow", x.extractFlow);
		o.add("fan_speed_relative", x.fanSpeedRelative).add("fan_speed_absolute", x.fanSpeedAbsolute);
		o.add("control_hysteresis", x.controlHysteresis).add("cooling_timer", x.coolingTimer).add("heating_timer", x.heatingTimer);
		o.add("supply_mass_flow", x.supplyMassFlow).add("extract_mass_flow", x.extractMassFlow);
		o.add("bypass_open", x.bypassOpen).add("supply_setpoint", x.supplySetpoint);
		o.add("frost_hysteresis", x.frostHysteresis).maybe("frost_valve_open", frostValveOpen(x.frostValveSteps, s.settings));
		o.add("frost_hours", x.frostHours).add("frost_speed_reduction", x.frostSpeedReduction);
		o.add("frost_sample_timer", x.frostSampleTimer).add("fan_speed", x.fanSpeed);
		o.maybe("extract_probe_heated", x.extractProbeHeated).maybe("supply_probe_heated", x.supplyProbeHeated);
		o.add("flow_setpoint", x.flowSetpoint).flag("adjusting", x.adjusting);
		o.add("fan_current_raw", x.fanCurrentRaw).add("fan_current_setpoint_raw", x.fanCurrentSetpointRaw);
		o.maybe("humidity", x.humidity).maybe("co2", x.co2);
	}
	if (s.counters)
		o.add("run_time", s.counters->runTime).add("filter_days", s.counters->filterDays)
			.add("filter_cleanings", s.counters->filterCleanings).add("lifespan", s.counters->lifespan);
	if (s.faultCounts)
		o.raw("fault_counts", array(*s.faultCounts, [](uint8_t n) { return std::to_string(n); }));
	if (s.faultHistory)
		o.raw("fault_history", array(*s.faultHistory, [](const FaultRecord &r) {
			return Object().text("fault", faultText(r.code)).add("hours", r.seconds / 3600).done();
		}));
	if (s.display)
		o.raw("display", display(*s.display));
	return o.done();
}

std::string zone(const State &s, uint8_t node) {
	const Zone &z = s.zone(node);
	const auto mode = z.mode();
	Object o;
	o.text("mode", mode ? key(*mode) : nullptr).maybe("demand", z.demand).add("timer", z.timer);
	if (node != node::kHouse)
		o.maybe("co2", z.co2).maybe("valve_open", z.valveOpen);
	o.text("source", z.source == Source::AddOn ? "addon" : z.source == Source::Remote ? "remote" : nullptr);
	o.text("via", z.via == Via::Mqtt ? "mqtt" : z.via == Via::Web ? "web" : nullptr);
	return o.flag("confirmed", z.confirmed).done();
}

std::string registers(const RegisterBlock &b) {
	Object o;
	o.add("node", b.node).add("first", b.first).add("count", b.count);
	if (b.values.empty())
		return o.raw("exception", b.exception ? std::to_string(b.exception) : "null").done();
	return o.raw("values", array(b.values, [](uint16_t value) { return std::to_string(value); })).done();
}

std::string overrides(const State &s) {
	Object o;
	o.maybe("hold_time", s.holdTime);
	for (const OverrideInfo &info : overrideList())
		if (const OverrideState &x = s.overrides[info.item]; x.known)
			o.raw(info.key, x.on ? Object().maybe("value", decodeOverride(info, x.raw, s.settings)).done() : "null");
	return o.done();
}

std::string rfId(const Remote &r) {
	char id[16];
	snprintf(id, sizeof id, "%02X:%02X:%02X", static_cast<unsigned>(r.rfId & 0xFF), static_cast<unsigned>(r.rfId >> 24), static_cast<unsigned>(r.rfId >> 16 & 0xFF));
	return id;
}

const char *remoteType(const Remote &r) {
	if (r.type == 0x00010025 || r.type == 0x00010028 || r.type == 0x0001002C) // the fan counts these as CO2 sensors
		return "co2_sensor";
	return r.type == 0 ? "rft" : nullptr; // a remote with only buttons has no type
}

std::string remotes(const State &s) {
	return array(s.remotes, [](const Remote &r) {
		return Object().add("node", r.node).text("type", remoteType(r)).text("name", r.name.c_str()).text("rf_id", rfId(r).c_str()).add("version", r.version)
			.maybe("last_heard", r.lastHeard).maybe("signal", r.signal).maybe("co2", r.co2).maybe("demand", r.demand)
			.maybe("last_command", r.lastCommand).done();
	});
}

std::string settings(const State &s, std::optional<uint8_t> only) {
	Object o;
	for (const SettingInfo &info : settingList())
		if (const Setting &x = s.settings[info.index]; x.known && (!only || *only == info.index))
			o.raw(info.key, Object().add("value", x.value).add("min", x.low).add("max", x.high).add("step", x.step)
				.flag("writable", info.writable).done());
	return o.done();
}

} // namespace hru::json
