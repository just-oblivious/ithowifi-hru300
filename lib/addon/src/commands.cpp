// SPDX-License-Identifier: GPL-3.0-or-later
#include "commands.h"

#include <algorithm>

namespace commands {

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
		if (f.kind == Field::Kind::Other)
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

} // namespace commands
