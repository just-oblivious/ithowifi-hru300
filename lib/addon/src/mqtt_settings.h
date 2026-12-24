// SPDX-License-Identifier: GPL-3.0-or-later
// The user's MQTT settings and their check.
#pragma once

#include <cstdint>
#include <string>

struct MqttSettings {
	std::string host; // empty: no MQTT
	uint16_t port = 1883;
	std::string username, password;
	std::string base = "hru300";
	std::string discoveryPrefix = "homeassistant"; // empty: no discovery

	bool operator==(const MqttSettings &) const = default;
};

// What is wrong with the settings. Empty if they are fine.
std::string findProblem(const MqttSettings &settings);
