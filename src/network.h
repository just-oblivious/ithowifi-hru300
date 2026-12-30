// SPDX-License-Identifier: GPL-3.0-or-later
// WiFi, with an access point of our own when the network can't be reached.
#pragma once

#include <cstdint>
#include <optional>
#include <origin.h>
#include <string>
#include <vector>

namespace network {

struct Settings {
	std::string ssid;
	std::string password;
	std::string hostname;
	bool dhcp = true;
	std::string address, mask, gateway, dns1, dns2;
	std::string apPassword; // of the access point
	std::string domains{kDefaultDomains}; // where the page may also open, with one space between them
	bool migrated = false;  // these are ithowifi's
};

struct Info {
	bool connected = false;
	bool accessPoint = false;
	std::string ssid, address, address6, mac;
	int signal = 0; // dBm
};

struct Network {
	std::string ssid;
	int signal = 0; // dBm
	bool open = false; // no password
};

// Uses our own settings, or else ithowifi's. With forceAccessPoint the access point starts at once.
void begin(bool forceAccessPoint);

const Settings &settings();
Info info();
// Whether this is the add-on's own address on its access point, in the byte order of the network.
bool isAccessPoint(uint32_t address);

// Checks and stores new settings. Empty when that worked, else what is wrong. They apply after a restart.
std::string store(const Settings &settings);
// Forgets our own settings, so that ithowifi's apply again after a restart.
void forget();

// Looks for networks in the background. False when that can't start now. Call these two from one task only.
bool startSearch();
// The networks of the last search, the strongest first. Nothing while a search runs.
std::optional<std::vector<Network>> found();

} // namespace network
