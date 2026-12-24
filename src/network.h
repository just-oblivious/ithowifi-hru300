// SPDX-License-Identifier: GPL-3.0-or-later
// WiFi, with an access point of our own when the network can't be reached.
#pragma once

#include <string>

namespace network {

struct Settings {
	std::string ssid;
	std::string password;
	std::string hostname;
	bool dhcp = true;
	std::string address, mask, gateway, dns1, dns2;
	std::string apPassword; // of the access point
	bool migrated = false;  // these are ithowifi's
};

struct Info {
	bool connected = false;
	bool accessPoint = false;
	std::string ssid, address, address6, mac;
	int signal = 0; // dBm
};

// Uses our own settings, or else ithowifi's. With forceAccessPoint the access point starts at once.
void begin(bool forceAccessPoint);

const Settings &settings();
Info info();

// Checks and stores new settings. Empty when that worked, else what is wrong. They apply after a restart.
std::string store(const Settings &settings);
// Forgets our own settings, so that ithowifi's apply again after a restart.
void forget();

} // namespace network
