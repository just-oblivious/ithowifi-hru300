// SPDX-License-Identifier: GPL-3.0-or-later
// Carries out commands for the unit. MQTT and the page both use these names and messages.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace control {

enum class Origin : uint8_t { Mqtt, Page };

struct Report {
	std::string command, payload; // empty for a refused command of the page
	const char *outcome;
	std::string reason; // empty when it worked
	uint32_t id = 0;    // from submit()
};

void begin();

// Starts a command, such as "zone/living" with {"mode":"low"}. Its report always comes, also when the command is refused.
// False when too many commands of the page wait for their report. The command is then dropped, without a report.
bool submit(Origin origin, uint32_t id, std::string command, std::string payload);

// The commands of this origin that have finished since the last call.
std::vector<Report> takeReports(Origin origin);

} // namespace control
