// SPDX-License-Identifier: GPL-3.0-or-later
// Connects the protocol library to the I2C bus.
//
// This version only reads. It starts by listening. Queries begin when the user asks for them, and nothing that changes
// the unit can leave the add-on.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <state.h>

namespace bus {

struct Traffic {
	uint32_t milliseconds;
	bool valid; // the length and the checksum are right
	std::vector<uint8_t> bytes;
};

// Looks for the board and keeps looking until it finds it.
void begin();

// Starts or stops the add-on's own queries.
void setReading(bool reading);
bool isReading();

hru::State state();
std::string diagnostics(); // JSON

// The latest messages after a number. It moves that number to the end.
std::vector<Traffic> traffic(uint32_t &number);

} // namespace bus
