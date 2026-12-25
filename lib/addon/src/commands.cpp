// SPDX-License-Identifier: GPL-3.0-or-later
#include "commands.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace commands {

namespace {

using hru::ModeCode;

constexpr struct {
	uint8_t node;
	const char *name;
} kZones[] = {{hru::node::kHouse, "house"}, {hru::node::kLiving, "living"}, {hru::node::kSleeping, "sleeping"}};

constexpr ModeCode kHouseModes[] = {ModeCode::Low, ModeCode::High, ModeCode::Auto};
constexpr ModeCode kOnlyHouseModes[] = {ModeCode::Low, ModeCode::Medium, ModeCode::High, ModeCode::Auto};
constexpr ModeCode kZoneModes[] = {ModeCode::Low, ModeCode::Medium, ModeCode::High, ModeCode::Auto, ModeCode::AutoNight};

} // namespace

std::optional<uint8_t> findZone(std::string_view name) {
	for (const auto &z : kZones)
		if (name == z.name)
			return z.node;
	return std::nullopt;
}

std::span<const ModeCode> modesOf(uint8_t node, bool duoZone) {
	if (node != hru::node::kHouse)
		return kZoneModes;
	return duoZone ? std::span<const ModeCode>(kHouseModes) : std::span<const ModeCode>(kOnlyHouseModes);
}

std::string parse(const std::vector<Field> &fields, uint8_t node, bool duoZone, Zone &out) {
	for (const Field &f : fields) {
		if (f.key == "mode") {
			for (const ModeCode mode : modesOf(node, duoZone))
				if (f.kind == Field::Kind::Text && f.text == key(mode))
					out.mode = mode;
			if (!out.mode) {
				std::string list;
				for (const ModeCode mode : modesOf(node, duoZone))
					list += (list.empty() ? "" : ", ") + std::string(key(mode));
				return "mode has to be one of: " + list;
			}
		} else if (f.key == "demand") {
			if (f.kind != Field::Kind::Null && (f.kind != Field::Kind::Number || !(f.number >= 0 && f.number <= 100)))
				return "demand has to be 0 to 100, or null";
			out.changesDemand = true;
			out.demand = f.kind == Field::Kind::Null ? std::nullopt : std::optional(static_cast<uint8_t>(std::lround(f.number)));
		} else if (f.key == "timer") {
			if (f.kind != Field::Kind::Number || (f.number != 10 && f.number != 20 && f.number != 30))
				return "timer has to be 10, 20, or 30 minutes";
			out.timer = static_cast<uint8_t>(f.number);
		} else {
			return "unknown key, use mode, demand, or timer";
		}
	}
	if (out.timer && (out.mode || out.changesDemand))
		return "send a timer without a mode or a demand";
	if (!out.timer && !out.mode && !out.changesDemand)
		return "no mode, demand, or timer in the message";
	return "";
}

std::string parse(const std::vector<Field> &fields, Overrides &out) {
	for (const Field &f : fields) {
		if (f.key == "hold_time") {
			if (f.kind != Field::Kind::Number || !(f.number >= hru::kMinHold && f.number <= hru::kMaxHold))
				return "hold_time has to be " + std::to_string(hru::kMinHold) + " to " + std::to_string(hru::kMaxHold) + " seconds";
			out.hold = static_cast<uint32_t>(f.number);
			continue;
		}
		const auto list = hru::overrideList();
		const auto info = std::ranges::find_if(list, [&](const hru::OverrideInfo &o) { return f.key == o.key; });
		if (info == list.end())
			return "unknown override";
		if (f.kind != Field::Kind::Number && f.kind != Field::Kind::Null)
			return std::string(info->key) + " has to be a number or null";
		if (f.kind == Field::Kind::Null)
			out.release.push_back(info->item);
		else
			out.set.push_back({info->item, f.number});
	}
	if (out.set.empty() && out.release.empty())
		return "no override in the message";
	if (!out.set.empty() && !out.release.empty())
		return "set and release overrides in separate messages";
	return "";
}

std::string parse(const std::vector<Field> &fields, const hru::Settings &settings, SettingWrite &out) {
	if (fields.size() != 1)
		return "send one setting in each message";
	const Field &f = fields[0];
	const hru::SettingInfo *info = hru::findSetting(f.key);
	if (!info)
		return "unknown setting";
	if (!info->writable)
		return f.key + " can't be changed";
	const hru::Setting &setting = settings[info->index];
	if (!setting.known)
		return "the add-on hasn't read this setting yet";
	if (f.kind != Field::Kind::Number || !setting.accepts(f.number)) {
		char text[120];
		snprintf(text, sizeof text, "%s has to be %g to %g in steps of %g", info->key, setting.low, setting.high, setting.step);
		return text;
	}
	out = {info->index, f.number};
	return "";
}

} // namespace commands
