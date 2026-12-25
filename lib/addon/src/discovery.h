// SPDX-License-Identifier: GPL-3.0-or-later
// The messages that let Home Assistant find the unit and its entities, one message per entity.
#pragma once

#include <functional>
#include <string>

#include <state.h>

namespace discovery {

struct AddOn {
	std::string id; // the end of the MAC address, so that two add-ons can use one broker
	std::string base;
	std::string prefix;
	std::string version;
	std::string address; // of the web page, may be empty
	bool control = false; // whether overrides and changes of settings are allowed
};

// Calls publish(topic, payload) for each entity that the unit has. Entities that need a value which the unit hasn't
// reported yet, such as those of the remotes, come in a later call. Without control, the entities for overrides and settings
// get an empty payload, which removes them.
void forEach(const hru::State &state, const AddOn &addOn, const std::function<void(const std::string &, const std::string &)> &publish);

} // namespace discovery
