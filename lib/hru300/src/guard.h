// SPDX-License-Identifier: GPL-3.0-or-later
// Decides whether a frame may go on the bus. Every frame passes through here, also those from debug injection. The fan
// checks very little itself: some values halt it, and some messages erase its settings.
//
// Queries are allowed unless they are known to change something. A frame that changes something is allowed only if this
// file knows it.
#pragma once

#include "modbus.h"
#include "overrides.h"

namespace hru {

enum class Refusal : uint8_t {
	None,
	Address,
	Message,       // the class or its length
	Override,      // changed without the client, which has to count them
	Setting,       // left out, or can't be changed
	SettingRange,  // out of range, or the range is not known yet
	OverrideItem,
	OverrideRange,
	HoldTime,
	Register,
	Mode,
	Demand,
	Timer,
};

const char *text(Refusal refusal);

Refusal check(const Frame &frame, const Settings &settings);

// While the fan pairs devices, only these messages may go out: the query for its status, and overrides, which would
// otherwise end after their hold time.
bool isAllowedWhilePairing(const Frame &frame);

// The mode codes that the fan can handle. Some of the others halt it.
bool isSafeMode(uint8_t code);

} // namespace hru
